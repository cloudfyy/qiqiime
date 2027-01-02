// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/service.h"
#include "common/config/cfgproto.h"
#include "common/config/config.h"
#include "common/ui/dialog.h"
#include "common/config/configclient.h"
#include "common/platform/fileutil.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/support/sound.h"
#include "common/support/wubicode.h"
#include "common/log/logger.h"
#include "common/ui/settings.h"
#include "common/ui/toolop.h"
#include "common/support/threadpool.h"
#include "ime/engine/dictpublish.h"

#include <oleauto.h>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace qiqi {

namespace {

constexpr const char* LangBarMenuIdToString(LangBarMenuId id) noexcept {
    switch (id) {
        case LangBarMenuId::SyncMenuState:     return "SyncMenuState";
        case LangBarMenuId::OpenEmoji:         return "OpenEmoji";
        case LangBarMenuId::ToggleChinese:     return "ToggleChinese";
        case LangBarMenuId::ToggleFullWidth:   return "ToggleFullWidth";
        case LangBarMenuId::TogglePunctuation: return "TogglePunctuation";
        case LangBarMenuId::DictJidian:        return "DictJidian";
        case LangBarMenuId::DictHaifeng:       return "DictHaifeng";
        case LangBarMenuId::ToggleExtraDict:   return "ToggleExtraDict";
        case LangBarMenuId::ToggleStatusBar:   return "ToggleStatusBar";
        case LangBarMenuId::OpenSettings:      return "OpenSettings";
        case LangBarMenuId::ToggleUiLanguage:  return "ToggleUiLanguage";
        case LangBarMenuId::OpenHelp:          return "OpenHelp";
        case LangBarMenuId::OpenAbout:         return "OpenAbout";
        default:                               return "Unknown";
    }
}

constexpr UINT_PTR kConfigRetryTimerId = 1;
constexpr UINT kConfigRetryDelayMs = 1000;
constexpr unsigned int kConfigMaxRefreshAttempts = 3;

constexpr bool IsRetryableUserDictionarySync(HRESULT result) noexcept {
    return result == HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION);
}

using DictionaryMailbox = ToolAsyncMailbox<std::variant<DictionaryFailure, UserPhraseWriteCompletion>>;

class DictionaryFailureMailboxObserver final : public DictionaryFailureObserver {
public:
    explicit DictionaryFailureMailboxObserver(
        std::shared_ptr<DictionaryMailbox> mailbox) noexcept
        : mailbox_(std::move(mailbox)) {}

    void OnDictionaryFailure(DictionaryFailure failure) noexcept override {
        std::ignore = log::CheckHResult(
            mailbox_->Post(failure),
            "IME::PostDictionaryFailure",
            log::Level::debug);
    }

    void OnUserPhraseWriteCompleted(UserPhraseWriteCompletion completion) noexcept override {
        std::ignore = log::CheckHResult(mailbox_->Post(std::move(completion)),
            "IME::PostUserPhraseResult");
    }

private:
    std::shared_ptr<DictionaryMailbox> mailbox_;
};

} // namespace

HRESULT QiQiTextService::InitializeDictionaryFailureNotifications() noexcept {
    try {
        auto mailbox = std::make_shared<DictionaryMailbox>();
        auto observer = std::make_shared<DictionaryFailureMailboxObserver>(mailbox);
        const HRESULT result = engine_.SetDictionaryFailureObserver(std::move(observer));
        if (FAILED(result)) return result;
        dictionary_failure_mailbox_ = std::move(mailbox);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::system_error& error) {
        return SystemErrorToHResult(error);
    }
}

void QiQiTextService::HandleDictionaryFailures() noexcept {
    const ComPtr<QiQiTextService> self_holder(this);
    if (!dictionary_failure_mailbox_) return;
    try {
        for (const auto& event : dictionary_failure_mailbox_->Take()) {
            if (const auto* phrase = std::get_if<UserPhraseWriteCompletion>(&event)) {
                if (log::CheckHResult(phrase->result, "IME::AddUserPhrase")) {
                    if (phrase->packed_code != 0 && !phrase->word.empty()) {
                        engine_.AddEntry(UnpackWubiCode(phrase->packed_code), phrase->word);
                    }
                    if (phrase->notify_config) std::ignore = NotifyGlobalConfigChanged();
                    PlayImeSound(SoundEffectKind::KeyClick);
                } else {
                    ShowSettingsToast(config_.ui_language, SettingsToastKind::AddUserWordFailure);
                }
                continue;
            }
            const auto& failure = std::get<DictionaryFailure>(event);
            switch (failure.kind) {
            case DictionaryFailureKind::Persistence:
                ShowSettingsToast(config_.ui_language, SettingsToastKind::DictionaryWriteFailure);
                break;
            case DictionaryFailureKind::UserDictionaryEdit:
                ShowSettingsToast(config_.ui_language, SettingsToastKind::DictionaryEditFailure);
                break;
            case DictionaryFailureKind::UserDictionarySync:
                if (!IsRetryableUserDictionarySync(failure.result)) {
                    ShowSettingsToast(config_.ui_language, SettingsToastKind::UserDictionaryUnavailable);
                }
                break;
            case DictionaryFailureKind::PhraseFrequencySync:
            case DictionaryFailureKind::PrimaryDictionarySync:
                ShowSettingsToast(config_.ui_language, SettingsToastKind::DictionarySyncFailure);
                break;
            case DictionaryFailureKind::PrimaryDictionaryPublish:
                ShowSettingsToast(config_.ui_language, SettingsToastKind::PrimaryDictionaryPublishFailure);
                break;
            }
        }
    } catch (const std::bad_alloc&) {
        std::ignore = log::CheckHResult(E_OUTOFMEMORY, "IME::HandleDictionaryFailures");
        ShowSettingsToast(config_.ui_language, SettingsToastKind::DictionaryEditFailure);
    } catch (const std::system_error& error) {
        std::ignore = log::CheckHResult(
            SystemErrorToHResult(error), "IME::HandleDictionaryFailures");
    } catch (...) {
        std::ignore = log::CheckHResult(E_UNEXPECTED, "IME::HandleDictionaryFailures");
    }
}

HRESULT QiQiTextService::LoadPhraseFrequenciesWithNotice() {
    if (!HasConfigRegistrySubKeyOverride()) {
        config::ConfigReadRoute route = config::ConfigReadRoute::Broker;
        const HRESULT routed = config::QueryProcessConfigReadRoute(route);
        if (!log::CheckHResult(routed, "IME::LoadPhraseFrequencies::Route")) {
            ShowSettingsToast(config_.ui_language, SettingsToastKind::DictionarySyncFailure);
            return routed;
        }
        if (route == config::ConfigReadRoute::BuiltinDefaults) return S_FALSE;
    }
    const HRESULT result = engine_.LoadPhraseFrequenciesResult(engine_.PhraseFreqPath());
    if (FAILED(result) &&
        result != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) &&
        result != HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) {
        std::ignore = log::CheckHResult(result, "IME::LoadPhraseFrequencies");
        ShowSettingsToast(config_.ui_language, SettingsToastKind::DictionarySyncFailure);
    }
    return result;
}

QiQiTextService::ReloadResult QiQiTextService::LoadExternalDictionaryNextToDll() {
    ReloadResult result;
    const std::filesystem::path module_path = GetModuleFilePath(g_dll_instance);
    if (module_path.empty()) {
        engine_.ClearExternalDictionaries();
        QIQI_LOG_WARN("GetModuleFileNameW failed when locating external dictionaries");
        result.Fail();
        ShowSettingsToast(config_.ui_language, SettingsToastKind::PrimaryDictionaryUnavailable);
        return result;
    }
    const std::filesystem::path dll_dir = module_path.parent_path();

    std::filesystem::path shared_primary_sync_directory;
    if (IsProcessAppContainer() &&
        config_.primary_dict == PrimaryDict::Custom) {
        const HRESULT shared = LoadSharedDictionarySyncDirectory(
            SharedDictionaryKind::SystemPrimaryDictionary,
            shared_primary_sync_directory);
        if (shared != S_OK) {
            std::ignore = log::CheckHResult(
                shared, "LoadExternalDictionary::primary snapshot directory");
        }
    }
    const PrimaryDictLoadSummary primary_summary =
        engine_.LoadConfiguredPrimaryDictionaries(
            config_, dll_dir, true, shared_primary_sync_directory);
    result.Observe(primary_summary.hr);
    if (primary_summary.primary_unavailable) {
        ShowSettingsToast(config_.ui_language, SettingsToastKind::PrimaryDictionaryUnavailable);
    } else if (primary_summary.used_fallback) {
        ShowSettingsToast(
            config_.ui_language,
            primary_summary.retained_previous
                ? SettingsToastKind::PrimaryDictionaryRetained
                : SettingsToastKind::PrimaryDictionaryFallback);
    }
    if (primary_summary.extra_unavailable) {
        ShowSettingsToast(config_.ui_language, SettingsToastKind::ExtraDictionaryUnavailable);
    }
    bool loaded_any = (primary_summary.loaded_count > 0);
    const bool has_custom_user_path = !config_.user_dict_path.empty();
    const std::filesystem::path user_path = has_custom_user_path
        ? ResolveConfiguredDictionaryPath(dll_dir, config_.user_dict_path)
        : GetDefaultUserDictPath();
    engine_.SetConfiguredUserDictPath(user_path, config_.user_dict_path);
    if (!IsProcessAppContainer()) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(user_path, ec);
        if (ec) {
            const HRESULT hr = HRESULT_FROM_WIN32(gsl::narrow_cast<DWORD>(ec.value()));
            std::ignore = log::CheckHResult(hr, "LoadExternalDictionaryNextToDll::user dictionary");
            result.Fail(hr);
            ShowSettingsToast(config_.ui_language, SettingsToastKind::UserDictionaryUnavailable);
        } else if (exists) {
            const bool loaded = engine_.LoadDictionaryFile(user_path);
            loaded_any |= loaded;
            if (!loaded) {
                result.Fail();
                ShowSettingsToast(config_.ui_language, SettingsToastKind::UserDictionaryUnavailable);
            }
        } else if (has_custom_user_path) {
            result.Fail();
            QIQI_LOG_WARN("Configured user dictionary '{}' does not exist",
                          WideToUtf8(user_path.wstring()));
            ShowSettingsToast(config_.ui_language, SettingsToastKind::UserDictionaryUnavailable);
        }
    }
    const HRESULT sharing = dictionary_publish::InitializeUserSharing(engine_);
    result.Observe(sharing);
    if (FAILED(sharing)) {
        std::ignore = log::CheckHResult(sharing, "IME::InitializeUserDictionarySharing");
        if (!IsRetryableUserDictionarySync(sharing)) {
            ShowSettingsToast(config_.ui_language, SettingsToastKind::UserDictionaryUnavailable);
        }
    }

    if (!loaded_any && config_.primary_dict != PrimaryDict::BuiltinOnly) {
        QIQI_LOG_DEBUG("External dictionaries not found in '{}', using builtin dictionary only",
                       WideToUtf8(dll_dir.wstring()));
    } else {
        QIQI_LOG_INFO("Dictionary initialization complete: {} external dictionary file(s) active (primary={}, fallback={})",
                      engine_.MappedDictionaryCount(),
                      PrimaryDictToString(config_.primary_dict),
                      primary_summary.used_fallback);
    }
    return result;
}

void QiQiTextService::InitCompartmentSinks() {
    if (!thread_mgr_) {
        return;
    }
    InitConfigAsyncWindow();
    config::ConfigReadRoute route = config::ConfigReadRoute::Broker;
    const HRESULT routed = config::QueryProcessConfigReadRoute(route);
    const bool route_known = log::CheckHResult(routed, "IME::QueryStorageCapabilities");
    ui_language_read_only_ = !route_known || route != config::ConfigReadRoute::Broker;
    if (route_known) {
        if (route == config::ConfigReadRoute::AppContainerRegistry) {
            ShowSettingsToast(config_.ui_language, SettingsToastKind::ReadOnlyEnvironment);
        } else if (route == config::ConfigReadRoute::BuiltinDefaults) {
            ShowSettingsToast(config_.ui_language, SettingsToastKind::BuiltinEnvironment);
        }
    }
    if (!HasConfigRegistrySubKeyOverride()) {
        config::Snapshot cached;
        if (config::CopyCachedSnapshot(
                cached) != S_OK) {
            RequestAsyncConfigRefresh();
        }
    }
    ITfCompartmentEventSink* const sink = this;

    // 1. Bind thread-scoped system compartments for bidirectional mode sync
    ComPtr<ITfCompartmentMgr> thread_comp_mgr;
    if (log::CheckHResult(thread_mgr_.As(&thread_comp_mgr),
                         "InitCompartmentSinks::QueryInterface(ITfCompartmentMgr)") && thread_comp_mgr) {
        if (activation_cancelled_) return;
        if (!openclose_comp_.Bind(thread_comp_mgr.Get(), GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, sink)) {
            QIQI_LOG_WARN("InitCompartmentSinks: failed to bind GUID_COMPARTMENT_KEYBOARD_OPENCLOSE");
        }
        if (activation_cancelled_) return;
        if (!convmode_comp_.Bind(thread_comp_mgr.Get(), GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, sink)) {
            QIQI_LOG_WARN("InitCompartmentSinks: failed to bind GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION");
        }
    }
    if (activation_cancelled_) return;

    // 2. Bind process-wide TSF Global Compartments for config/dict broadcast & status bar position
    ComPtr<ITfCompartmentMgr> global_mgr;
    if (!log::CheckHResult(thread_mgr_->GetGlobalCompartment(&global_mgr),
                          "InitCompartmentSinks::GetGlobalCompartment", log::Level::debug) || !global_mgr) {
        return;
    }
    if (activation_cancelled_) return;
    if (!global_config_comp_.Bind(global_mgr.Get(), kGuidCompartmentConfigVersion, sink)) {
        QIQI_LOG_WARN("InitCompartmentSinks: failed to bind kGuidCompartmentConfigVersion");
    }
    if (activation_cancelled_) return;
    if (global_pos_comp_.Bind(global_mgr.Get(), kGuidCompartmentStatusBarPos, sink)) {
        if (activation_cancelled_) return;
        SyncStatusBarPositionFromGlobalCompartment();
    } else {
        QIQI_LOG_WARN("InitCompartmentSinks: failed to bind kGuidCompartmentStatusBarPos");
    }
}

void QiQiTextService::UninitCompartmentSinks() noexcept {
    UninitConfigAsyncWindow();
    DisconnectPasswordContext();
    if (password_previous_chinese_) {
        engine_.SetChineseMode(*password_previous_chinese_);
        password_previous_chinese_.reset();
    }
    DisconnectActiveContextAccessSinks();
    convmode_comp_.Reset();
    openclose_comp_.Reset();
    global_pos_comp_.Reset();
    global_config_comp_.Reset();
}

LRESULT CALLBACK QiQiTextService::ConfigAsyncWndProc(
        HWND hwnd,
        UINT message,
        WPARAM wparam,
        LPARAM lparam) noexcept {
        QiQiTextService* self = nullptr;
        if (message == WM_NCCREATE) {
            const auto* create =
                reinterpret_cast<
                    const CREATESTRUCTW*>(
                        lparam);
            self = static_cast<QiQiTextService*>(
                create->lpCreateParams);
            ::SetWindowLongPtrW(
                hwnd,
                GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(
                    self));
        } else {
            self =
                reinterpret_cast<QiQiTextService*>(
                    ::GetWindowLongPtrW(
                        hwnd,
                        GWLP_USERDATA));
        }
        if (self) {
            if (message ==
                kConfigAsyncRefreshRequestMessage) {
                config::Snapshot snapshot;
                const HRESULT result =
                    config::ReadSnapshot(
                        snapshot);
                self
                    ->config_refresh_inflight_
                    .store(
                        false,
                        std::memory_order_release);
                try {
                    self
                        ->HandleAsyncConfigResult(
                            result);
                } catch (
                    const std::exception&) {
                    QIQI_LOG_ERROR(
                        "Config refresh "
                        "handler failed");
                }
                return 0;
            }
            if (message ==
                kPrimaryDictionaryPublishRequestMessage) {
                self->RequestAsyncPrimaryDictionaryPublish();
                return 0;
            }
            if (message ==
                kPrimaryDictionaryPublishResultMessage) {
                self->HandleAsyncPrimaryDictionaryPublishResult(
                    config::DecodeAsyncResult(
                        wparam));
                return 0;
            }
            if (message == kDictionaryFailureMessage) {
                self->HandleDictionaryFailures();
                return 0;
            }
            if (message == kQuickSettingsSaveResultMessage) {
                self->HandleQuickSettingsSaveResult(config::DecodeAsyncResult(wparam), lparam != 0);
                return 0;
            }
            if (message == WM_TIMER &&
                wparam ==
                    kConfigRetryTimerId) {
                ::KillTimer(
                    hwnd,
                    kConfigRetryTimerId);
                self->RequestAsyncConfigRefresh();
                return 0;
            }
            if (message == WM_DESTROY) {
                ::SetWindowLongPtrW(
                    hwnd,
                    GWLP_USERDATA,
                    0);
                return 0;
            }
        }
        return ::DefWindowProcW(
            hwnd,
            message,
            wparam,
            lparam);
    }

    void QiQiTextService::InitConfigAsyncWindow() noexcept {
        if (config_async_window_.load(
                std::memory_order_relaxed)) {
            return;
        }
        const WNDCLASSEXW window_class{
            .cbSize = sizeof(window_class),
            .lpfnWndProc =
                &QiQiTextService::
                    ConfigAsyncWndProc,
            .hInstance = g_dll_instance,
            .lpszClassName =
                kConfigAsyncWndClass,
        };
        if (!::RegisterClassExW(
                &window_class) &&
            ::GetLastError() !=
                ERROR_CLASS_ALREADY_EXISTS) {
            QIQI_LOG_ERROR(
                "Config async window class "
                "registration failed "
                "(error={})",
                ::GetLastError());
            return;
        }
        const HWND window =
            ::CreateWindowExW(
                0,
                kConfigAsyncWndClass,
                L"",
                0,
                0,
                0,
                0,
                0,
                HWND_MESSAGE,
                nullptr,
                g_dll_instance,
                this);
        if (!window) {
            QIQI_LOG_ERROR(
                "Config async window creation "
                "failed (error={})",
                ::GetLastError());
            return;
        }
        config_async_window_.store(
            window,
            std::memory_order_release);
        if (dictionary_failure_mailbox_) {
            dictionary_failure_mailbox_->BindNotificationWindow(
                window, kDictionaryFailureMessage);
            HandleDictionaryFailures();
        }
    }

    void QiQiTextService::UninitConfigAsyncWindow() noexcept {
        const HWND window =
            config_async_window_.exchange(
                nullptr,
                std::memory_order_acq_rel);
        if (dictionary_failure_mailbox_) {
            dictionary_failure_mailbox_->UnbindNotificationWindow(window);
        }
        if (window && !::DestroyWindow(window)) {
            QIQI_LOG_WARN(
                "Config async window teardown "
                "failed (error={})",
                ::GetLastError());
        }
        config_refresh_requested_.store(
            false,
            std::memory_order_release);
        config_refresh_inflight_.store(
            false,
            std::memory_order_release);
    }

    void QiQiTextService::RequestAsyncConfigRefresh() noexcept {
        config_refresh_requested_.store(
            true,
            std::memory_order_relaxed);
        bool expected = false;
        if (!config_refresh_inflight_
                 .compare_exchange_strong(
                     expected,
                     true,
                     std::memory_order_acq_rel)) {
            return;
        }
        config_refresh_requested_.store(
            false,
            std::memory_order_release);
        const HWND window =
            config_async_window_.load(
                std::memory_order_acquire);
        if (!window ||
            !::PostMessageW(
                window,
                kConfigAsyncRefreshRequestMessage,
                0,
                0)) {
            const DWORD error =
                window
                    ? ::GetLastError()
                    : ERROR_NOT_READY;
            config_refresh_inflight_.store(
                false,
                std::memory_order_release);
            QIQI_LOG_ERROR(
                "Config async refresh could "
                "not be queued (error={})",
                error);
        }
    }

void QiQiTextService::
    ScheduleAsyncPrimaryDictionaryPublish()
        noexcept {
    const HWND window =
        config_async_window_.load(
            std::memory_order_acquire);
    if (!window) {
        QIQI_LOG_WARN(
            "Primary dictionary publish deferred "
            "without an async window");
        return;
    }
    if (!::PostMessageW(
            window,
            kPrimaryDictionaryPublishRequestMessage,
            0,
            0)) {
        QIQI_LOG_WARN(
            "Primary dictionary publish request "
            "post failed (error={})",
            ::GetLastError());
    }
}

void QiQiTextService::
    RequestAsyncPrimaryDictionaryPublish()
        noexcept {
    primary_dictionary_publish_requested_
        .store(
            true,
            std::memory_order_relaxed);
    if (IsProcessAppContainer() ||
        !composition_lifecycle_.IsActive()) {
        return;
    }
    bool expected = false;
    if (!primary_dictionary_publish_inflight_
             .compare_exchange_strong(
                 expected,
                 true,
                 std::memory_order_acq_rel)) {
        return;
    }
    primary_dictionary_publish_requested_
        .store(
            false,
            std::memory_order_release);
    try {
        struct PrimaryDictionaryPublishWork {
            QiQiConfig config;
            std::filesystem::path
                module_directory;
        };
        auto work =
            std::make_shared<
                const PrimaryDictionaryPublishWork>(
                    config_,
                    GetModuleFilePath(
                        g_dll_instance)
                        .parent_path());
        const ComPtr<QiQiTextService>
            self(this);
        const HRESULT submitted =
            SubmitModuleCallback(
                [self,
                 work]() noexcept {
                    const HRESULT result =
                        dictionary_publish::
                            PublishConfiguredPrimaryDictionary(
                                work->config,
                                work
                                    ->module_directory);
                    self
                        ->primary_dictionary_publish_inflight_
                        .store(
                            false,
                            std::memory_order_release);
                    const HWND window =
                        self
                            ->config_async_window_
                            .load(
                                std::memory_order_acquire);
                    if (window &&
                        !::PostMessageW(
                            window,
                            kPrimaryDictionaryPublishResultMessage,
                            config::EncodeAsyncResult(
                                result),
                            0)) {
                        std::ignore =
                            log::CheckHResult(
                                result,
                                "Primary dictionary async publish");
                        QIQI_LOG_WARN(
                            "Primary dictionary publish "
                            "completion post failed "
                            "(error={})",
                            ::GetLastError());
                    } else if (!window) {
                        std::ignore =
                            log::CheckHResult(
                                result,
                                "Primary dictionary async publish");
                    }
                });
        if (FAILED(submitted)) {
            primary_dictionary_publish_inflight_
                .store(
                    false,
                    std::memory_order_release);
            std::ignore =
                log::CheckHResult(
                    submitted,
                    "RequestAsyncPrimaryDictionaryPublish");
        }
    } catch (const std::bad_alloc&) {
        primary_dictionary_publish_inflight_
            .store(
                false,
                std::memory_order_release);
        std::ignore =
            log::CheckHResult(
                E_OUTOFMEMORY,
                "RequestAsyncPrimaryDictionaryPublish");
    } catch (...) {
        primary_dictionary_publish_inflight_
            .store(
                false,
                std::memory_order_release);
        std::ignore =
            log::CheckHResult(
                E_UNEXPECTED,
                "RequestAsyncPrimaryDictionaryPublish");
    }
}

void QiQiTextService::
    HandleAsyncPrimaryDictionaryPublishResult(
        HRESULT result) noexcept {
    const ComPtr<QiQiTextService> self_holder(this);
    std::ignore =
        log::CheckHResult(
            result,
            "Primary dictionary async publish");
    if (FAILED(result)) {
        ShowSettingsToast(
            config_.ui_language, SettingsToastKind::PrimaryDictionaryPublishFailure);
    }
    if (primary_dictionary_publish_requested_
            .load(
                std::memory_order_acquire)) {
        RequestAsyncPrimaryDictionaryPublish();
    }
}

void QiQiTextService::HandleAsyncConfigResult(
        HRESULT result) {
        const ComPtr<QiQiTextService> self_holder(this);
        if (SUCCEEDED(result)) {
            config_refresh_attempts_ = 0;
            const auto reload =
                ReloadConfigIfModified();
            if (!reload.succeeded) {
                QIQI_LOG_ERROR(
                    "Config cache application "
                    "failed (hr=0x{:08X})",
                    gsl::narrow_cast<unsigned long>(
                        reload.error));
            }
        } else {
            QIQI_LOG_ERROR(
                "Async config refresh failed "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    result));
            if (config_refresh_attempts_ <
                kConfigMaxRefreshAttempts) {
                ++config_refresh_attempts_;
                const HWND window =
                    config_async_window_.load(
                        std::memory_order_acquire);
                if (window &&
                    !::SetTimer(
                        window,
                        kConfigRetryTimerId,
                        kConfigRetryDelayMs,
                        nullptr)) {
                    QIQI_LOG_ERROR(
                        "Config retry timer failed "
                        "(error={})",
                        ::GetLastError());
                    ShowSettingsToast(config_.ui_language, SettingsToastKind::ConfigRefreshFailure);
                }
            } else {
                ShowSettingsToast(config_.ui_language, SettingsToastKind::ConfigRefreshFailure);
            }
        }
        if (config_refresh_requested_.load(
                std::memory_order_acquire)) {
            RequestAsyncConfigRefresh();
        }
    }
void QiQiTextService::ConnectActiveContextAccessSinks(ITfContext* context) {
    DisconnectActiveContextAccessSinks();
    context_access_.Reset();
    if (!context || !composition_lifecycle_.IsActive()) {
        return;
    }
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context};
    ITfStatusSink* const status_sink = this;
    std::ignore = context_status_sink_.Advise(context, IID_ITfStatusSink, status_sink);
    if (!IsEditSessionCurrent(ticket)) {
        DisconnectActiveContextAccessSinks();
        return;
    }
    ComPtr<ITfCompartmentMgr> comp_mgr;
    if (!log::CheckHResult(context->QueryInterface(IID_PPV_ARGS(&comp_mgr)),
                          "ConnectActiveContextAccessSinks::QueryInterface(ITfCompartmentMgr)", log::Level::debug) ||
        !comp_mgr) {
        return;
    }
    if (!IsEditSessionCurrent(ticket)) {
        DisconnectActiveContextAccessSinks();
        return;
    }
    ITfCompartmentEventSink* const sink = this;
    std::ignore = context_disabled_comp_.Bind(comp_mgr.Get(), GUID_COMPARTMENT_KEYBOARD_DISABLED, sink);
    if (!IsEditSessionCurrent(ticket)) {
        DisconnectActiveContextAccessSinks();
        return;
    }
    std::ignore = context_empty_comp_.Bind(comp_mgr.Get(), GUID_COMPARTMENT_EMPTYCONTEXT, sink);
    if (!IsEditSessionCurrent(ticket)) {
        DisconnectActiveContextAccessSinks();
    }
}

void QiQiTextService::DisconnectActiveContextAccessSinks() noexcept {
    context_empty_comp_.Reset();
    context_disabled_comp_.Reset();
    context_status_sink_.Reset();
}

STDMETHODIMP QiQiTextService::OnStatusChange(ITfContext* pic, DWORD /*dwFlags*/) {
    if (pic && pic == password_context_.Get()) {
        RefreshPasswordContext();
    }
    if (!pic || !composition_lifecycle_.IsActive() || pic != composition_lifecycle_.Context().Get()) {
        return S_OK;
    }
    HandleActiveContextAccessChanged();
    return S_OK;
}

bool QiQiTextService::IsPasswordObservationCurrent(uint64_t revision) const noexcept {
    return composition_lifecycle_.IsActive() && password_context_revision_ == revision;
}

void QiQiTextService::DisconnectPasswordContext() noexcept {
    ++password_context_revision_;
    const HWND window = std::exchange(password_window_, nullptr);
    password_document_ = nullptr;
    const auto context = std::move(password_context_);
    const auto sink = std::move(password_edit_sink_);
    if (window && !::RemoveWindowSubclass(
            window, &PasswordWindowSubclassProc, reinterpret_cast<UINT_PTR>(this))) {
        QIQI_LOG_WARN("Password mode: RemoveWindowSubclass returned FALSE");
    }
}

void QiQiTextService::ObserveFocusedPasswordContext() {
    if (!composition_lifecycle_.IsActive() || !thread_mgr_) return;
    const uint64_t revision = password_context_revision_;
    const auto manager = thread_mgr_;
    ComPtr<ITfDocumentMgr> document;
    const HRESULT hr = manager->GetFocus(&document);
    if (!IsPasswordObservationCurrent(revision)) return;
    if (log::CheckHResult(hr, "Password mode::GetFocus", log::Level::debug)) {
        ObservePasswordDocument(document.Get());
    }
}

void QiQiTextService::ObservePasswordDocument(ITfDocumentMgr* document) {
    const uint64_t revision = password_context_revision_;
    const ComPtr<ITfDocumentMgr> owner(document);
    if (!document) {
        DisconnectPasswordContext();
        return;
    }
    ComPtr<ITfContext> context;
    const HRESULT hr = owner->GetTop(&context);
    if (!IsPasswordObservationCurrent(revision)) return;
    if (log::CheckHResult(hr, "Password mode::GetTop", log::Level::debug)) {
        ObservePasswordContext(context.Get(), document);
    } else {
        DisconnectPasswordContext();
    }
}

void QiQiTextService::ObservePasswordContext(ITfContext* context, ITfDocumentMgr* document) {
    if (context == password_context_.Get()) {
        if (context) RefreshPasswordContext();
        return;
    }
    const uint64_t focus_revision = focus_revision_;
    const uint64_t disconnected_revision = password_context_revision_ + 1;
    DisconnectPasswordContext();
    if (!context || !IsPasswordObservationCurrent(disconnected_revision) ||
        focus_revision != focus_revision_) return;
    password_context_ = context;
    password_document_ = document;
    const uint64_t revision = password_context_revision_;
    const ComPtr<ITfContext> target(context);
    auto connection = std::make_unique<ScopedTfSinkConnection>();
    ITfTextEditSink* const sink = this;
    std::ignore = connection->Advise(context, IID_ITfTextEditSink, sink);
    if (!IsPasswordObservationCurrent(revision)) return;
    password_edit_sink_ = std::move(connection);
    ComPtr<ITfContextView> view;
    const HRESULT view_hr = target->GetActiveView(&view);
    if (!IsPasswordObservationCurrent(revision)) return;
    if (log::CheckHResult(view_hr, "Password mode::GetActiveView", log::Level::debug) && view) {
        HWND window = nullptr;
        const HRESULT window_hr = view->GetWnd(&window);
        if (!IsPasswordObservationCurrent(revision)) return;
        if (log::CheckHResult(window_hr, "Password mode::GetWnd", log::Level::debug) &&
            InspectConfirmedCurrentThreadEditWindow(window).is_native_edit) {
            if (::SetWindowSubclass(window, &PasswordWindowSubclassProc,
                                    reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this))) {
                password_window_ = window;
            } else {
                QIQI_LOG_WARN("Password mode: SetWindowSubclass returned FALSE");
            }
        }
    }
    RefreshPasswordContext();
}

LRESULT CALLBACK QiQiTextService::PasswordWindowSubclassProc(
    HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) {
    auto* const service = reinterpret_cast<QiQiTextService*>(data);
    const ComPtr<QiQiTextService> keep_alive(service);
    // Native password changes can remove TSF focus inside DefSubclassProc.
    if (service->password_window_ == hwnd &&
        ((message == EM_SETPASSWORDCHAR && wparam != 0) ||
         (message == WM_STYLECHANGED && InspectConfirmedCurrentThreadEditWindow(hwnd).is_password))) {
        try {
            service->UpdatePasswordMode(true);
        } catch (const std::bad_alloc&) {
            QIQI_LOG_ERROR("Password mode: allocation failed while entering native password state");
        }
    }
    const LRESULT result = ::DefSubclassProc(hwnd, message, wparam, lparam);
    if (message == WM_NCDESTROY) {
        if (service->password_window_ == hwnd) service->password_window_ = nullptr;
        std::ignore = ::RemoveWindowSubclass(hwnd, &PasswordWindowSubclassProc, id);
    } else if (service->password_window_ == hwnd &&
               (message == EM_SETPASSWORDCHAR || message == WM_STYLECHANGED)) {
        try {
            service->RefreshPasswordContext();
        } catch (const std::bad_alloc&) {
            QIQI_LOG_ERROR("Password mode: allocation failed while refreshing native edit state");
        }
    }
    return result;
}

void QiQiTextService::RefreshPasswordContext() {
    if (!password_context_ || !composition_lifecycle_.IsActive()) return;
    const uint64_t revision = ++password_context_revision_;
    if (InspectConfirmedCurrentThreadEditWindow(password_window_).is_password) {
        UpdatePasswordMode(true);
        return;
    }
    const auto target = password_context_;
    const ComPtr<QiQiTextService> self(this);
    const auto session = MakeComObject<LambdaEditSession>(
        [self, target, revision](TfEditCookie cookie) -> HRESULT {
            self->UpdatePasswordModeInSession(cookie, target.Get(), revision);
            return S_OK;
        });
    HRESULT session_hr = S_OK;
    HRESULT request_hr = target->RequestEditSession(
        client_id_, session.Get(), TF_ES_SYNC | TF_ES_READ, &session_hr);
    if (!IsPasswordObservationCurrent(revision)) return;
    if (request_hr == TF_E_SYNCHRONOUS || request_hr == TF_E_LOCKED ||
        (SUCCEEDED(request_hr) && (session_hr == TF_E_SYNCHRONOUS || session_hr == TF_E_LOCKED))) {
        request_hr = target->RequestEditSession(
            client_id_, session.Get(), TF_ES_ASYNCDONTCARE | TF_ES_READ, &session_hr);
    }
    if (log::CheckHResult(request_hr, "Password mode::RequestEditSession", log::Level::debug)) {
        std::ignore = log::CheckHResult(session_hr, "Password mode::DoEditSession", log::Level::debug);
    }
}

void QiQiTextService::UpdatePasswordModeInSession(
    TfEditCookie cookie, ITfContext* context, uint64_t revision) {
    const auto current = [this, context, revision]() noexcept {
        return IsPasswordObservationCurrent(revision) && password_context_.Get() == context;
    };
    if (!current()) return;
    if (InspectConfirmedCurrentThreadEditWindow(password_window_).is_password) {
        UpdatePasswordMode(true);
        return;
    }
    const auto scope = QueryContextInputScopeInSession(
        cookie, gsl::not_null<ITfContext*>(context), current);
    if (!current()) return;
    if (scope.classification == InputScopeClassification::QueryError) {
        std::ignore = log::CheckHResult(scope.hr, "Password mode::QueryContextInputScopeInSession");
        return;
    }
    UpdatePasswordMode(scope.classification == InputScopeClassification::PasswordOrPin);
}

STDMETHODIMP QiQiTextService::OnEndEdit(ITfContext* context, TfEditCookie cookie, ITfEditRecord*) {
    if (context && context == password_context_.Get() && composition_lifecycle_.IsActive()) {
        UpdatePasswordModeInSession(cookie, context, ++password_context_revision_);
    }
    return S_OK;
}

void QiQiTextService::UpdatePasswordMode(bool password) {
    if (password) {
        if (!password_previous_chinese_) password_previous_chinese_ = engine_.IsChineseMode();
        if (!engine_.IsChineseMode()) return;
        engine_.SetChineseMode(false);
        ResetCompositionAndUI();
    } else {
        if (!password_previous_chinese_) return;
        const bool previous = *password_previous_chinese_;
        password_previous_chinese_.reset();
        engine_.SetChineseMode(previous);
    }
    if (!composition_lifecycle_.IsActive()) return;
    QIQI_LOG_DEBUG("Password mode: temporary_english={}, chinese={}", password, engine_.IsChineseMode());
    SyncTsfCompartments();
}

void QiQiTextService::PrefetchActiveContextInputScope(gsl::not_null<ITfContext*> context) {
    if (!CanQueryContextAccess(context.get()) || client_id_ == TF_CLIENTID_NULL) {
        return;
    }
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.get()};
    if (!IsEditSessionCurrent(ticket) || !context_access_.NeedsScopeQuery(ticket)) {
        return;
    }
    const ContextFacts fast_facts = ReadFastContextFacts(
        context.get(), InputScopeClassification::Unknown,
        [this, ticket]() noexcept { return IsEditSessionCurrent(ticket); });
    if (!IsEditSessionCurrent(ticket) || fast_facts.HasError() || fast_facts.IsBlocked()) {
        return;
    }
    ComPtr<ITfContext> ctx_holder(context.get());
    ComPtr<QiQiTextService> self_holder(this);
    const ComPtr<LambdaEditSession> session = MakeComObject<LambdaEditSession>(
        [self_holder, ctx_holder, ticket](TfEditCookie ec) -> HRESULT {
            if (!self_holder->IsEditSessionCurrent(ticket)) {
                return S_OK;
            }
            std::ignore = self_holder->EvaluateContextAccessInSession(
                ec, gsl::not_null<ITfContext*>(ctx_holder.Get()), ticket, true);
            return S_OK;
        });
    HRESULT session_hr = S_OK;
    const HRESULT req_hr = context->RequestEditSession(
        client_id_, session.Get(), TF_ES_ASYNCDONTCARE | TF_ES_READ, &session_hr);
    const log::LogContext act_ctx{log::Keyword::Input, log::Opcode::Info, &current_lifecycle_activity_, nullptr};
    std::ignore = log::CheckHResult(req_hr, "PrefetchInputScope::RequestEditSession", log::Level::debug, act_ctx);
    if (SUCCEEDED(req_hr)) {
        std::ignore = log::CheckHResult(session_hr, "PrefetchInputScope::DoEditSession", log::Level::debug, act_ctx);
    }
}

void QiQiTextService::HandleActiveContextAccessChanged() {
    if (GetInputBlockReason() != InputBlockReason::None) {
        return;
    }
    context_access_.OnDynamicStateChanged();
    QIQI_LOG_ACT_INFO(
        log::Level::debug,
        log::Keyword::Input,
        &current_lifecycle_activity_,
        "ContextAccess(service={}, rev={}, stage=dynamic-state-changed, has_active_context={})",
        service_log_id_, context_access_.Revision(), composition_lifecycle_.Context() != nullptr);
    if (ITfContext* const active_ctx = composition_lifecycle_.Context().Get()) {
        const AccessPolicy policy = EvaluateContextAccess(active_ctx, true);
        if (policy.can_input && composition_lifecycle_.Context().Get() == active_ctx) {
            PrefetchActiveContextInputScope(gsl::not_null<ITfContext*>(active_ctx));
        }
    }
}

bool QiQiTextService::NotifyGlobalConfigChanged() noexcept {
    if (!global_config_comp_ || client_id_ == TF_CLIENTID_NULL) {
        QIQI_LOG_WARN("NotifyGlobalConfigChanged: global compartment or client ID unavailable");
        return false;
    }
    if (FAILED(global_config_comp_.IncrementInt4(client_id_))) {
        QIQI_LOG_WARN("NotifyGlobalConfigChanged: IncrementInt4 failed");
        return false;
    }
    QIQI_LOG_DEBUG("NotifyGlobalConfigChanged: broadcast Global Compartment config version={}",
        global_config_comp_.ReadInt4(0));
    return true;
}

void QiQiTextService::SaveGlobalStatusBarPosition(POINT pos) noexcept {
    if (!global_pos_comp_ || client_id_ == TF_CLIENTID_NULL) {
        return;
    }
    const LONG packed = PackScreenPointToLong(pos);
    if (FAILED(global_pos_comp_.WriteInt4(client_id_, packed))) {
        QIQI_LOG_WARN("SaveGlobalStatusBarPosition: SetValue(pos=({}, {})) failed", pos.x, pos.y);
    } else {
        QIQI_LOG_DEBUG("SaveGlobalStatusBarPosition: broadcast Global Compartment pos=({}, {})", pos.x, pos.y);
    }
}

HRESULT QiQiTextService::SyncStatusBarPositionFromGlobalCompartment(bool* changed) noexcept {
    if (changed) *changed = false;
    if (is_mmc_host_ || !global_pos_comp_ || !status_bar_) {
        return S_FALSE;
    }
    const uint64_t revision = focus_revision_;
    constexpr LONG kUnsetSentinel = INT32_MIN;
    LONG packed = kUnsetSentinel;
    const HRESULT hr = global_pos_comp_.TryReadInt4(packed);
    if (hr != S_OK) return hr;
    if (revision != focus_revision_ || !status_bar_) return S_FALSE;
    if (packed == kUnsetSentinel || packed == 0) {
        return S_FALSE;
    }
    const POINT shared_pos = UnpackLongToScreenPoint(packed);
    if (shared_pos.x != status_bar_->Position().x || shared_pos.y != status_bar_->Position().y) {
        status_bar_->SetPosition(shared_pos);
        QIQI_LOG_DEBUG("SyncStatusBarPositionFromGlobalCompartment: synced pos=({}, {})",
                       shared_pos.x, shared_pos.y);
        if (changed) *changed = true;
    }
    return S_OK;
}

void QiQiTextService::SyncEngineFromSystemCompartments(REFGUID changed_guid) {
    if (syncing_compartments_) {
        return;
    }
    bool changed = false;
    if (IsEqualGUID(changed_guid, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE) && openclose_comp_) {
        const bool want_chinese = (openclose_comp_.ReadInt4(1) != 0);
        if (want_chinese != engine_.IsChineseMode()) {
            SetChineseModeAndFinishComposition(composition_lifecycle_.Context().Get(), want_chinese);
            changed = true;
        }
    } else if (IsEqualGUID(changed_guid, GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION) && convmode_comp_) {
        const LONG conv = convmode_comp_.ReadInt4(0);
        const bool want_chinese = (conv & TF_CONVERSIONMODE_NATIVE) != 0;
        const bool want_full_width = (conv & TF_CONVERSIONMODE_FULLSHAPE) != 0;
        const bool compartment_cn_punct =
            (conv & TF_CONVERSIONMODE_SYMBOL) != 0;
        const bool punctuation_mismatch =
            compartment_cn_punct !=
            engine_.IsChinesePunctuation();

        if (want_chinese != engine_.IsChineseMode()) {
            SetChineseModeAndFinishComposition(composition_lifecycle_.Context().Get(), want_chinese);
            changed = true;
        }
        if (want_full_width != engine_.IsFullWidthMode()) {
            engine_.SetFullWidthMode(want_full_width);
            changed = true;
        }
        if (punctuation_mismatch) {
            QIQI_LOG_INFO(
                "Preserving QiQi Chinese punctuation across external TSF compartment change "
                "(raw_conversion={}, cn_punct={}, compartment_cn_punct={})",
                conv,
                engine_.IsChinesePunctuation(),
                compartment_cn_punct);
        }
        changed |= punctuation_mismatch;
    }

    if (changed) {
        QIQI_LOG_INFO("Synchronized external TSF compartment change (cn={}, full_width={}, cn_punct={})",
                      engine_.IsChineseMode(), engine_.IsFullWidthMode(), engine_.IsChinesePunctuation());
        SyncTsfCompartments();
    }
}

STDMETHODIMP QiQiTextService::OnChange(REFGUID rguid) {
    if (IsEqualGUID(rguid, kGuidCompartmentConfigVersion)) {
        QIQI_LOG_DEBUG("ITfCompartmentEventSink::OnChange(kGuidCompartmentConfigVersion) received");
        if (HasConfigRegistrySubKeyOverride()) {
            ReloadConfigIfModified();
        } else {
            config_refresh_attempts_ = 0;
            RequestAsyncConfigRefresh();
        }
    } else if (IsEqualGUID(rguid, kGuidCompartmentStatusBarPos)) {
        QIQI_LOG_DEBUG("ITfCompartmentEventSink::OnChange(kGuidCompartmentStatusBarPos) received");
        SyncStatusBarPositionFromGlobalCompartment();
    } else if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE) ||
               IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION)) {
        SyncEngineFromSystemCompartments(rguid);
    } else if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_DISABLED) ||
               IsEqualGUID(rguid, GUID_COMPARTMENT_EMPTYCONTEXT)) {
        HandleActiveContextAccessChanged();
    }
    return S_OK;
}

void QiQiTextService::HandleLangBarMenuAction(LangBarMenuId action_id) {
    if (action_id == LangBarMenuId::SyncMenuState) {
        RequestAsyncConfigRefresh();
        ReloadConfigIfModified();
        SyncTsfCompartments();
        return;
    }
    QIQI_LOG_INFO("HandleLangBarMenuAction invoked (action={} [{}])",
                  LangBarMenuIdToString(action_id), static_cast<unsigned int>(action_id));
    switch (action_id) {
        case LangBarMenuId::ToggleChinese:
            ToggleModeAndFinishComposition(composition_lifecycle_.Context().Get());
            break;
        case LangBarMenuId::ToggleFullWidth:
            engine_.ToggleFullWidthMode();
            SyncTsfCompartments();
            break;
        case LangBarMenuId::TogglePunctuation:
            engine_.ToggleChinesePunctuation();
            SyncTsfCompartments();
            break;
        case LangBarMenuId::DictJidian:
            if (config_.primary_dict != PrimaryDict::Jidian) {
                QiQiConfig updated_config = config_;
                updated_config.primary_dict = PrimaryDict::Jidian;
                PersistAndSyncQuickConfigChange(std::move(updated_config), true);
            }
            break;
        case LangBarMenuId::DictHaifeng:
            if (config_.primary_dict != PrimaryDict::Haifeng) {
                QiQiConfig updated_config = config_;
                updated_config.primary_dict = PrimaryDict::Haifeng;
                PersistAndSyncQuickConfigChange(std::move(updated_config), true);
            }
            break;
        case LangBarMenuId::ToggleExtraDict:
            if (config_.primary_dict == PrimaryDict::Jidian) {
                QiQiConfig updated_config = config_;
                updated_config.enable_jidian_extra = !updated_config.enable_jidian_extra;
                PersistAndSyncQuickConfigChange(std::move(updated_config), true);
            }
            break;
        case LangBarMenuId::ToggleStatusBar: {
            QiQiConfig updated_config = config_;
            updated_config.show_status_bar = !updated_config.show_status_bar;
            PersistAndSyncQuickConfigChange(std::move(updated_config), false);
            break;
        }
        case LangBarMenuId::ToggleUiLanguage: {
            if (ui_language_read_only_) {
                QIQI_LOG_CAT_INFO(log::Keyword::Config,
                    "Interface language quick switch unavailable without a writable configuration route");
                ShowSettingsToast(config_.ui_language, SettingsToastKind::ReadOnlyEnvironment);
                break;
            }
            QiQiConfig updated_config = config_;
            updated_config.ui_language = (ResolveUiLanguage(updated_config.ui_language) == UiLanguage::EnUs)
                ? UiLanguage::ZhCn
                : UiLanguage::EnUs;
            PersistAndSyncQuickConfigChange(std::move(updated_config), false);
            break;
        }
        case LangBarMenuId::OpenSettings:
            Show(nullptr, kChineseSimplifiedLangId, kGuidProfileWubi86);
            break;
        case LangBarMenuId::OpenEmoji:
            if (status_bar_) {
                if (const auto button = status_bar_->EmojiButtonAnchor()) {
                    std::ignore = OpenEmojiPicker(nullptr, button);
                }
            }
            break;
        case LangBarMenuId::OpenHelp:
            ShowHelpDialog(g_dll_instance, nullptr, config_.ui_language);
            break;
        case LangBarMenuId::OpenAbout:
            ShowAboutDialog(g_dll_instance, nullptr, config_.ui_language);
            break;
    }
}

// ITfFnConfigure
STDMETHODIMP QiQiTextService::GetDisplayName(BSTR* pbstrName) noexcept {
    const auto& str = GetUiStrings(config_.ui_language);
    return CopyToBstr(str.configure_display_name, pbstrName);
}

HRESULT QiQiTextService::ApplyDynamicEngineSettings() noexcept {
    HRESULT skin_result = S_OK;
    if (HasConfigRegistrySubKeyOverride()) {
        skin_result =
            UpdateImeSkinSnapshot(
                config_.ime_skin_id,
                ime_skin_snapshot_);
        std::ignore = log::CheckHResult(
            skin_result,
            "QiQiTextService::"
            "ApplyDynamicEngineSettings"
            "(UpdateImeSkinSnapshot)");
    } else {
        config::Snapshot config_snapshot;
        HRESULT config_result =
            config::CopyCachedSnapshot(
                config_snapshot);
        if (config_result != S_OK) {
            config::ConfigReadRoute route =
                config::ConfigReadRoute::
                    Broker;
            const HRESULT route_result =
                config::
                    QueryProcessConfigReadRoute(
                        route);
            if (FAILED(route_result) &&
                route ==
                    config::ConfigReadRoute::
                        Broker) {
                QIQI_LOG_WARN(
                    "Config read route query "
                    "failed (hr=0x{:08X})",
                    gsl::narrow_cast<
                        unsigned long>(
                            route_result));
            } else if (
                route !=
                config::ConfigReadRoute::
                    Broker) {
                config_result =
                    config::ReadSnapshot(
                        config_snapshot);
            }
        }
        if (config_result == S_OK) {
            skin_result =
                UpdateImeSkinSnapshot(
                    config_.ime_skin_id,
                    config_snapshot
                        .skin_catalog,
                    ime_skin_snapshot_);
            std::ignore = log::CheckHResult(
                skin_result,
                "QiQiTextService::"
                "ApplyDynamicEngineSettings"
                "(UpdateImeSkinSnapshot)");
        } else if (
            config_.ime_skin_id ==
            ImeSkinId::Default) {
            ime_skin_snapshot_.reset();
        } else {
            QIQI_LOG_WARN(
                "Skin snapshot unavailable "
                "without configuration cache "
                "(hr=0x{:08X})",
                gsl::narrow_cast<
                    unsigned long>(
                        config_result));
            skin_result =
                FAILED(config_result)
                    ? config_result
                    : HRESULT_FROM_WIN32(
                        ERROR_NOT_READY);
        }
    }
    if (engine_.PageSize() != std::clamp<size_t>(config_.page_size, 1, 9))
        engine_.SetPageSize(config_.page_size);
    engine_.SetAutoCommit4Code(config_.auto_commit_4code);
    engine_.SetPushCommit5th(config_.push_commit_5th);
    engine_.SetSemicolonQuoteQuickSelect(config_.semicolon_quote_quick_select);
    engine_.SetPhraseCharSelection(config_.phrase_char_selection);
    engine_.SetShowCodeHint(config_.show_code_hint);
    engine_.SetEnableCodeCompletion(config_.enable_code_completion);
    engine_.SetEnableZTempEnglish(config_.enable_z_temp_english);
    engine_.SetDynamicPhraseFreq(config_.dynamic_phrase_freq);
    engine_.SetBeepOnEmpty4Code(config_.beep_on_empty_4code);
    engine_.SetBeepOnDup4Code(config_.beep_on_dup_4code);
    engine_.SetClearOnEmpty4Code(config_.clear_on_empty_4code);
    engine_.SetEnableKeySound(config_.enable_key_sound);
    engine_.SetUpDownPageTurn(config_.up_down_page_turn);
    engine_.SetSpaceEnterMode(config_.space_enter_mode);
    const HRESULT pinyin = engine_.SetPinyinFeatures(
        config_.enable_z_pinyin_lookup,
        config_.show_pinyin_hint);
    if (!log::CheckHResult(pinyin, "IME::SetPinyinFeatures")) {
        ShowSettingsToast(config_.ui_language, SettingsToastKind::PinyinUnavailable);
    }
    return FAILED(skin_result)
        ? skin_result
        : pinyin;
}

HRESULT QiQiTextService::ApplyOutputConversion(KeyProcessResult& update) {
    const HRESULT result = engine_.SetOutputConversion(config_.output_conversion, update);
    if (!log::CheckHResult(result, "IME::SetOutputConversion")) {
        ShowSettingsToast(config_.ui_language, SettingsToastKind::ConversionUnavailable);
    }
    return result;
}

bool QiQiTextService::PersistAndSyncQuickConfigChange(QiQiConfig updated_config, bool reload_dicts) {
    const trace::Context config_trace =
        trace::CreateContext(
            &current_lifecycle_activity_);
    bool relay = false;
    HRESULT save_result = S_OK;
    if (IsProcessAppContainer() && !HasConfigRegistrySubKeyOverride()) {
        save_result = config::QueryProcessCanUseBroker(relay);
    }
    if (SUCCEEDED(save_result)) {
        if (relay) {
            save_result = config_.restricted_app_persistence
                ? QueueQuickSettingsRelay(updated_config, config_trace) : kRestrictedAppPersistenceDisabled;
        } else {
            save_result = SaveConfigResult(updated_config, config_trace);
        }
    }
    if (FAILED(save_result)) {
        QIQI_LOG_ERROR(
            "Quick settings broker save "
            "failed; keeping the current "
            "configuration "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                save_result));
        ShowSettingsToast(config_.ui_language, SettingsToastKind::SaveFailure);
        return false;
    }
    if (relay) return true;

    config_ = std::move(updated_config);
    SetSettingsToastCooldown(
        config_.toast_notice_cooldown);
    UpdateSettingsToastLanguage(config_.ui_language);
    SyncSavedConfigChange(reload_dicts);
    config::Snapshot saved_snapshot;
    if (config::CopyCachedSnapshot(
            saved_snapshot) == S_OK &&
        FAILED(saved_snapshot
                   .notification_result)) {
        ShowSettingsToast(config_.ui_language, SettingsToastKind::NotificationFailure);
    }
    return true;
}

HRESULT QiQiTextService::QueueQuickSettingsRelay(const QiQiConfig& updated_config, const trace::Context& trace) noexcept {
    if (!config_async_window_.load(std::memory_order_acquire) || config_registry_sequence_ == 0) {
        RequestAsyncConfigRefresh();
        return HRESULT_FROM_WIN32(ERROR_NOT_READY);
    }
    if (quick_settings_save_inflight_.exchange(true, std::memory_order_acq_rel)) {
        return HRESULT_FROM_WIN32(ERROR_BUSY);
    }

    namespace wire = broker::cfgproto;
    HRESULT queued = E_UNEXPECTED;
    try {
        wire::QuickSettingsChange change{config_registry_sequence_, {}};
        if (updated_config.primary_dict != config_.primary_dict) {
            change.fields.push_back({wire::QuickField::PrimaryDictionary, static_cast<uint32_t>(updated_config.primary_dict)});
        }
        if (updated_config.enable_jidian_extra != config_.enable_jidian_extra) {
            change.fields.push_back({wire::QuickField::JidianExtra, updated_config.enable_jidian_extra ? 1u : 0u});
        }
        if (updated_config.show_status_bar != config_.show_status_bar) {
            change.fields.push_back({wire::QuickField::ShowStatusBar, updated_config.show_status_bar ? 1u : 0u});
        }
        if (updated_config.ui_language != config_.ui_language) {
            change.fields.push_back({wire::QuickField::UiLanguage, static_cast<uint32_t>(updated_config.ui_language)});
        }
        const ComPtr<QiQiTextService> self(this);
        queued = SubmitModuleCallback([self, change = std::move(change), trace]() noexcept {
            wire::QuickSettingReceipt receipt;
            const HRESULT result = config::SaveQuickSettings(change, trace, receipt);
            std::ignore = log::CheckHResult(receipt.notification_result, "Quick settings relay notification");
            self->quick_settings_save_inflight_.store(false, std::memory_order_release);
            const HWND window = self->config_async_window_.load(std::memory_order_acquire);
            if (!window || !::PostMessageW(window, kQuickSettingsSaveResultMessage, config::EncodeAsyncResult(result),
                    FAILED(receipt.notification_result) ? 1 : 0)) {
                QIQI_LOG_ERROR("Quick settings relay completion could not be posted (error={})",
                    window ? ::GetLastError() : ERROR_NOT_READY);
            }
        });
    } catch (const std::bad_alloc&) {
        queued = E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        queued = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    }
    if (FAILED(queued)) quick_settings_save_inflight_.store(false, std::memory_order_release);
    return queued;
}

void QiQiTextService::HandleQuickSettingsSaveResult(HRESULT result, bool notification_failed) noexcept {
    const ComPtr<QiQiTextService> self_holder(this);
    if (!log::CheckHResult(result, "Quick settings relay save")) {
        ShowSettingsToast(config_.ui_language, SettingsToastKind::SaveFailure);
    } else if (notification_failed) {
        ShowSettingsToast(config_.ui_language, SettingsToastKind::NotificationFailure);
    }
    RequestAsyncConfigRefresh();
}

void QiQiTextService::SyncSavedConfigChange(bool reload_dicts) {
    if (reload_dicts) {
        const auto reloaded =
            LoadExternalDictionaryNextToDll();
        if (reloaded.succeeded &&
            composition_lifecycle_
                .IsActive()) {
            ScheduleAsyncPrimaryDictionaryPublish();
        }
    }
    config_registry_sequence_ =
        HasConfigRegistrySubKeyOverride()
            ? QueryRegistryConfigSequence()
            : config::CachedRevision();
    SyncTsfCompartments();
}

STDMETHODIMP QiQiTextService::Show(HWND hwndParent, LANGID /*langid*/, REFGUID /*rguidProfile*/) {
    QIQI_LOG_INFO("Opening Settings dialog");
    ReloadConfigIfModified();
    const HRESULT result = OpenStandaloneSettings(
        g_dll_instance,
        hwndParent,
        config_.ui_language);
    std::ignore = log::CheckHResult(
        result, "QiQiTextService::OpenSettings");
    return result;
}

void QiQiTextService::UpdateUiIndicators() {
    SyncEmojiSettings();
    LangBarState lb_state{};
    lb_state.chinese_mode = engine_.IsChineseMode();
    lb_state.full_width = engine_.IsFullWidthMode();
    lb_state.chinese_punct = engine_.IsChinesePunctuation();
    lb_state.show_status_bar = config_.show_status_bar;
    lb_state.show_emoji = config_.enable_emoji && (activate_flags_ & TF_TMAE_UIELEMENTENABLEDONLY) == 0;
    lb_state.emoji_hotkey_registered = config_.emoji_hotkey_enabled && EmojiHotkeyRegistered();
    lb_state.primary_dict = config_.primary_dict;
    lb_state.enable_jidian_extra = config_.enable_jidian_extra;
    lb_state.ui_language = config_.ui_language;
    lb_state.ui_language_read_only = ui_language_read_only_;
    lb_state.display = GetDisplayPreferences(config_);
    lb_state.skin_snapshot = ime_skin_snapshot_;

    if (candidate_ui_) {
        candidate_ui_->SetUiLanguage(config_.ui_language);
    }
    if (langbar_btn_) {
        langbar_btn_->UpdateState(lb_state);
    }
    if (status_bar_ && thread_mgr_) {
        const auto revision = focus_revision_;
        const auto activation = composition_lifecycle_.Epoch().activation;
        HWND popup_owner = nullptr;
        const bool allow_show = lb_state.show_status_bar &&
            CanShowStatusBar(popup_owner, is_mmc_host_ ? ::GetForegroundWindow() : nullptr);
        if (revision == focus_revision_ && activation == composition_lifecycle_.Epoch().activation) {
            status_bar_->UpdateState(lb_state, allow_show, popup_owner);
        }
    }
    if (const auto candidate_ui = candidate_ui_) {
        candidate_ui->SetSkinSnapshot(ime_skin_snapshot_);
        candidate_ui->SetDisplayPreferences(GetDisplayPreferences(config_));
        candidate_ui->SetFontPreferences(GetCandidateFontPreferences(config_));
        candidate_ui->SetLayout(config_.candidate_layout);
        candidate_ui->SetShowWubiDecomposition(
            config_.show_wubi_decomposition && (activate_flags_ & TF_TMAE_UIELEMENTENABLEDONLY) == 0,
            config_.show_wubi_graphic);
    }
    if (const auto emoji_ui = emoji_ui_; emoji_ui && emoji_session_) {
        ApplyEmojiAppearance(*emoji_ui.Get());
    }
}

void QiQiTextService::SyncTsfCompartments() {
    if (password_previous_chinese_) engine_.SetChineseMode(false);
    QIQI_LOG_ACT_INFO(
        log::Level::debug,
        log::Keyword::Config,
        &current_lifecycle_activity_,
        "SyncTsfCompartments(service={}, attempt={}, chinese={}, thread_mgr={}, client_valid={}, syncing={}, langbar={}, openclose={}, conversion={})",
        service_log_id_, shift_tap_.Sequence(), engine_.IsChineseMode(), thread_mgr_ != nullptr,
        client_id_ != TF_CLIENTID_NULL, syncing_compartments_, langbar_btn_ != nullptr,
        static_cast<bool>(openclose_comp_), static_cast<bool>(convmode_comp_));
    if (activation_cancelled_) return;
    UpdateUiIndicators();

    if (!thread_mgr_ || client_id_ == TF_CLIENTID_NULL || syncing_compartments_ || activation_cancelled_) {
        return;
    }
    syncing_compartments_ = true;
    const auto reset_guard = gsl::finally([this]() noexcept {
        syncing_compartments_ = false;
    });

    if (openclose_comp_) {
        const LONG value = engine_.IsChineseMode() ? 1 : 0;
        const HRESULT hr = openclose_comp_.WriteInt4(client_id_, value);
        QIQI_LOG_ACT_INFO(
            log::Level::debug,
            log::Keyword::Config,
            &current_lifecycle_activity_,
            "SyncTsfCompartments(service={}, attempt={}, compartment=openclose, value={}, hr=0x{:08x})",
            service_log_id_, shift_tap_.Sequence(), value, gsl::narrow_cast<unsigned int>(hr));
    }
    if (activation_cancelled_) return;

    LONG conv_mode = 0;
    if (engine_.IsChineseMode()) {
        conv_mode |= TF_CONVERSIONMODE_NATIVE;
    }
    if (engine_.IsFullWidthMode()) {
        conv_mode |= TF_CONVERSIONMODE_FULLSHAPE;
    }
    if (engine_.IsChinesePunctuation()) {
        conv_mode |= TF_CONVERSIONMODE_SYMBOL;
    }
    if (convmode_comp_) {
        const HRESULT hr = convmode_comp_.WriteInt4(client_id_, conv_mode);
        QIQI_LOG_ACT_INFO(
            log::Level::debug,
            log::Keyword::Config,
            &current_lifecycle_activity_,
            "SyncTsfCompartments(service={}, attempt={}, compartment=conversion, value={}, hr=0x{:08x})",
            service_log_id_, shift_tap_.Sequence(), conv_mode, gsl::narrow_cast<unsigned int>(hr));
    }
}

QiQiTextService::ReloadResult QiQiTextService::ReloadConfigIfModified(uint64_t focus_log_id) {
    ComPtr<QiQiTextService> candidate_refresh_owner;
    ReloadResult result;
    const bool trace = log::ShouldLog(log::Level::debug, log::Keyword::Config);
    const bool dictionary_modified = engine_.HasModifiedMappedDictionary();
    const bool primary_dictionary_modified =
        engine_
            .HasModifiedPrimaryDictionary();
    bool primary_publish_scheduled =
        false;
    bool dictionaries_ready = true;
    unsigned int dictionary_reload_calls = 0;
    std::string_view config_status = "not-checked";
    std::string_view phrase_frequency_status = "not-requested";
    uint64_t checked_revision = 0;
    bool checked_same_revision = false;
    bool checked_same_value = false;
    bool completed = false;
    const auto trace_reload = gsl::finally([&]() noexcept {
        if (trace) {
            QIQI_LOG_ACT_INFO(
                log::Level::debug,
                log::Keyword::Config,
                &current_lifecycle_activity_,
                "ReloadConfigIfModified(focus_id={}, config_status={}, dictionary_modified={}, "
                "dictionary_reload_calls={}, mapped_dicts={}, phrase_frequency_status={}, "
                "completed={}) config(snapshot_revision={}, applied_revision={}, "
                "same_revision={}, same_value={})",
                focus_log_id, config_status, dictionary_modified, dictionary_reload_calls,
                engine_.MappedDictionaryCount(), phrase_frequency_status, completed,
                checked_revision, config_registry_sequence_, checked_same_revision,
                checked_same_value);
        }
    });
    if (dictionary_modified) {
        QIQI_LOG_ACT_INFO(
            log::Level::info,
            log::Keyword::Dictionary,
            &current_lifecycle_activity_,
            "Detected modified dictionary file on disk; hot-reloading external dictionaries");
        ++dictionary_reload_calls;
        result = LoadExternalDictionaryNextToDll();
        dictionaries_ready = result.succeeded;
        if (result.succeeded &&
            primary_dictionary_modified &&
            composition_lifecycle_
                .IsActive()) {
            ScheduleAsyncPrimaryDictionaryPublish();
            primary_publish_scheduled =
                true;
        }
    }
    if (config_.dynamic_phrase_freq) {
        result.Observe(engine_.SynchronizePhraseFrequencies());
    }

    config::Snapshot snapshot;
    HRESULT snapshot_result = S_OK;
    if (HasConfigRegistrySubKeyOverride()) {
        if (!LoadConfigFromRegistry(
                snapshot.value,
                &snapshot.revision)) {
            snapshot_result =
                E_FAIL;
        }
    } else {
        snapshot_result =
            config::CopyCachedSnapshot(
                snapshot);
        if (snapshot_result != S_OK) {
            config::ConfigReadRoute route =
                config::ConfigReadRoute::
                    Broker;
            const HRESULT route_result =
                config::
                    QueryProcessConfigReadRoute(
                        route);
            if (FAILED(route_result) &&
                route ==
                    config::ConfigReadRoute::
                        Broker) {
                QIQI_LOG_WARN(
                    "ReloadConfigIfModified: "
                    "config read route query "
                    "failed (hr=0x{:08X})",
                    gsl::narrow_cast<
                        unsigned long>(
                        route_result));
            } else if (
                route !=
                config::ConfigReadRoute::
                    Broker) {
                snapshot_result =
                    config::ReadSnapshot(
                        snapshot);
                if (snapshot_result == S_OK) {
                    QIQI_LOG_INFO(
                        "ReloadConfigIfModified: "
                        "loaded local configuration "
                        "snapshot (route={})",
                        config::
                        ConfigReadRouteName(
                            route));
                } else {
                    QIQI_LOG_WARN(
                        "ReloadConfigIfModified: "
                        "local configuration "
                        "fallback failed "
                        "(hr=0x{:08X})",
                        gsl::narrow_cast<
                        unsigned long>(
                            snapshot_result));
                }
            } else {
                QIQI_LOG_WARN(
                    "ReloadConfigIfModified: "
                    "broker snapshot unavailable "
                    "(hr=0x{:08X})",
                    gsl::narrow_cast<
                        unsigned long>(
                        snapshot_result));
            }
        }
    }
    const bool same_revision =
        snapshot_result == S_OK &&
        snapshot.revision ==
            config_registry_sequence_;
    const bool same_value =
        snapshot_result == S_OK &&
        snapshot.value == config_;
    const bool refresh_shared_directories = same_value && !same_revision &&
        !HasConfigRegistrySubKeyOverride() && IsProcessAppContainer();
    if (refresh_shared_directories) {
        // Publishing a channel advances the snapshot without changing any user preferences.
        const HRESULT sharing = engine_.InitializeUserDictionarySharing(
            std::move(snapshot.user_dict_sync_directory), snapshot.revision != 0 ? S_OK : S_FALSE);
        std::ignore = log::CheckHResult(sharing, "Refresh shared user dictionary directory");
        result.Observe(sharing);
        if (config_.primary_dict == PrimaryDict::Custom) {
            engine_.SetSharedPrimaryDictionaryDirectory(std::move(snapshot.primary_dict_sync_directory));
        }
    } else if (!dictionary_modified) {
        result.Observe(engine_.SynchronizeUserDictionary());
    }
    checked_revision =
        snapshot_result == S_OK
            ? snapshot.revision
            : 0;
    checked_same_revision =
        same_revision;
    checked_same_value =
        same_value;
    if (snapshot_result != S_OK ||
        same_value) {
        config_status =
            snapshot_result != S_OK
                ? (HasConfigRegistrySubKeyOverride()
                       ? "sequence-unavailable"
                       : "cache-unavailable")
                : "unchanged";
        if (snapshot_result != S_OK) {
            result.Fail();
            QIQI_LOG_WARN(
                "ReloadConfigIfModified: "
                "broker snapshot unavailable "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    snapshot_result));
        } else {
            config_registry_sequence_ =
                snapshot.revision;
            const std::optional<
                ImeSkinSnapshot>
                previous =
                    ime_skin_snapshot_;
            const HRESULT skin_result =
                UpdateImeSkinSnapshot(
                    config_.ime_skin_id,
                    snapshot.skin_catalog,
                    ime_skin_snapshot_);
            if (!log::CheckHResult(
                    skin_result,
                    "ReloadConfigIfModified::"
                    "ReapplySkinSnapshot")) {
                result.Fail(skin_result);
            } else if (
                previous !=
                ime_skin_snapshot_) {
                QIQI_LOG_ACT_INFO(
                    log::Level::debug,
                    log::Keyword::Config,
                    &current_lifecycle_activity_,
                    "Rebuilt candidate skin snapshot "
                    "without config value change "
                    "(selected={}, revision={})",
                    ImeSkinIdToString(
                        config_.ime_skin_id),
                    snapshot.revision);
            }
            if (candidate_ui_) {
                candidate_ui_
                    ->SetSkinSnapshot(
                    ime_skin_snapshot_);
            }
        }
        completed = true;
        return result;
    }

    const bool primary_configuration_changed =
        snapshot.value.primary_dict !=
            config_.primary_dict ||
        snapshot.value.enable_jidian_extra !=
            config_.enable_jidian_extra ||
        snapshot.value.primary_dict_path !=
            config_.primary_dict_path;
    const bool dictionary_configuration_changed =
        primary_configuration_changed ||
        snapshot.value.user_dict_path != config_.user_dict_path;
    const bool shared_user_directory_changed =
        IsProcessAppContainer() && !HasConfigRegistrySubKeyOverride() &&
        snapshot.user_dict_sync_directory != engine_.SharedUserDictionaryDirectory();
    const bool pinyin_hint_changed =
        snapshot.value.show_pinyin_hint !=
        config_.show_pinyin_hint;
    const bool persistence_changed = snapshot.value.restricted_app_persistence != config_.restricted_app_persistence;
    QiQiConfig updated =
        std::move(snapshot.value);
    config_status =
        same_revision
            ? "reconciled"
            : "load-failed";
    if (snapshot.revision != 0) {
        config_registry_sequence_ =
            snapshot.revision;
        config_status = "loaded";
        config_ = std::move(updated);
        if (persistence_changed && IsProcessAppContainer()) {
            const HRESULT configured = dictionary_publish::ConfigureDataBroker(engine_,
                ShouldUseDataBrokerForAuthoritativeWrites(), config_.restricted_app_persistence);
            if (!log::CheckHResult(configured, "IME::RefreshDataBrokerPolicy")) result.Fail(configured);
        }
        SetSettingsToastCooldown(
            config_.toast_notice_cooldown);
        UpdateSettingsToastLanguage(config_.ui_language);
        const HRESULT applied =
            ApplyDynamicEngineSettings();
        if (FAILED(applied)) {
            result.Fail(applied);
        }
        if (config_.dynamic_phrase_freq && !engine_.PhraseFreqPath().empty()) {
            const bool loaded = SUCCEEDED(LoadPhraseFrequenciesWithNotice());
            phrase_frequency_status = loaded ? "loaded" : "load-failed";
            if (!loaded) result.Fail();
        }
        if (dictionary_configuration_changed && !dictionary_modified) {
            ++dictionary_reload_calls;
            const auto dictionaries = LoadExternalDictionaryNextToDll();
            dictionaries_ready = dictionaries.succeeded;
            if (!dictionaries.succeeded) result.Fail(dictionaries.error);
        } else if (shared_user_directory_changed && !dictionary_modified) {
            const HRESULT sharing = engine_.InitializeUserDictionarySharing(
                std::move(snapshot.user_dict_sync_directory), S_OK);
            std::ignore = log::CheckHResult(sharing, "IME::RefreshSharedUserDictionary");
            result.Observe(sharing);
            if (FAILED(sharing) && !IsRetryableUserDictionarySync(sharing)) {
                ShowSettingsToast(config_.ui_language, SettingsToastKind::UserDictionaryUnavailable);
            }
        }
        if (primary_configuration_changed &&
            !primary_publish_scheduled &&
            dictionaries_ready &&
            composition_lifecycle_
                .IsActive()) {
            ScheduleAsyncPrimaryDictionaryPublish();
        }
        KeyProcessResult update;
        if (pinyin_hint_changed &&
            engine_.ShowPinyinHint() ==
                config_.show_pinyin_hint) {
            const HRESULT refreshed =
                engine_
                    .RefreshCandidateDisplay(
                        update);
            if (!log::CheckHResult(
                    refreshed,
                    "ReloadConfigIfModified::"
                    "PinyinHints")) {
                result.Fail(refreshed);
            }
        }
        KeyProcessResult filter_update;
        const HRESULT filters = engine_.SetCandidateFilters(config_.single_character_mode, config_.full_code_practice, filter_update);
        if (!log::CheckHResult(filters, "ReloadConfigIfModified::CandidateFilters")) {
            result.Fail(filters);
            if (config_.full_code_practice) {
                ShowSettingsToast(config_.ui_language, SettingsToastKind::FullCodeUnavailable);
            }
        } else if (
            filter_update.action ==
                KeyActionType::UpdateState) {
            update =
                std::move(filter_update);
        }
        KeyProcessResult character_set_update;
        const HRESULT character_set =
            engine_.SetCharacterSetFilter(
                config_.character_set_filter,
                character_set_update);
        if (!log::CheckHResult(
                character_set,
                "ReloadConfigIfModified::"
                "CharacterSetFilter")) {
            result.Fail(character_set);
            if (config_.character_set_filter !=
                CharacterSetFilter::AllUnicode) {
                ShowSettingsToast(
                    config_.ui_language,
                    SettingsToastKind::
                        CharacterSetUnavailable);
            }
        } else if (
            character_set_update.action ==
            KeyActionType::UpdateState) {
            update =
                std::move(character_set_update);
        }
        KeyProcessResult conversion_update;
        if (const HRESULT converted = ApplyOutputConversion(conversion_update); FAILED(converted)) {
            result.Fail(converted);
        } else if (conversion_update.action == KeyActionType::UpdateState) {
            update = std::move(conversion_update);
        }
        if (update.action == KeyActionType::UpdateState) {
            candidate_refresh_owner = this;
            const auto context = composition_lifecycle_.Context();
            if (context) ApplyEngineResult(context.Get(), update);
        }
        SyncTsfCompartments();
        QIQI_LOG_ACT_INFO(
            log::Level::info,
            log::Keyword::Config,
            &current_lifecycle_activity_,
            "Hot-reloaded modified user configuration from broker cache (dict={}, mapped_dicts={})",
            PrimaryDictToString(config_.primary_dict),
            engine_.MappedDictionaryCount());
    } else {
        result.Fail();
        QIQI_LOG_WARN("ReloadConfigIfModified: configuration load failed");
    }
    completed = true;
    return result;
}

} // namespace qiqi
