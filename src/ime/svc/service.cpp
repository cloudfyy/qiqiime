// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/service.h"
#include "ime/engine/dictpublish.h"
#include "common/config/config.h"
#include "ime/tsf/catmgr.h"
#include "ime/tsf/dispattr.h"
#include "ime/comp/target.h"
#include "ime/ui/candsearch.h"
#include "common/platform/fileutil.h"
#include "common/config/configclient.h"
#include "common/support/guids.h"
#include "common/log/logger.h"
#include "common/log/metric.h"
#include "common/ui/settings.h"
#include "common/version.h"

#include <oleauto.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cwchar>
#include <string>

namespace qiqi {

namespace {

std::atomic<uint64_t> next_service_log_id{0};

struct PreservedKeyDef {
    const GUID* guid;
    UINT vkey;
    UINT modifiers;
    const wchar_t* desc;
};

constexpr std::array<PreservedKeyDef, 4> kPreservedKeys = {{
    {&kGuidPreservedKeyToggleMode,        VK_SPACE,      TF_MOD_CONTROL, L"切换中英文"},
    {&kGuidPreservedKeyToggleFullWidth,   VK_SPACE,      TF_MOD_SHIFT,   L"切换全半角"},
    {&kGuidPreservedKeyTogglePunctuation, VK_OEM_PERIOD, TF_MOD_CONTROL, L"切换中英文标点"},
    {&kGuidPreservedKeyAddUserWord,       VK_OEM_PLUS,   TF_MOD_CONTROL, L"剪贴板快捷造词"},
}};
constexpr TF_PRESERVEDKEY kEmojiPreservedKey{VK_OEM_PERIOD, TF_MOD_CONTROL | TF_MOD_LALT | TF_MOD_SHIFT};

} // namespace

QiQiTextService::QiQiTextService(HINSTANCE instance)
    : service_log_id_(++next_service_log_id), composition_lifecycle_(service_log_id_) {
    std::ignore = log::EnsureInitialized();
    dictionary_publish::ConfigurePublishers(engine_);
    engine_.SetMetricContext(service_log_id_);
    uint64_t initial_revision = 0;
    if (HasConfigRegistrySubKeyOverride()) {
        if (!LoadConfigFromRegistry(
                config_,
                &initial_revision,
                GetActiveConfigRegistrySubKey())) {
            initial_revision = 0;
            config_ = {};
            const HRESULT initialized =
                SaveConfigToRegistryResult(
                    config_,
                    GetActiveConfigRegistrySubKey());
            if (FAILED(initialized)) {
                std::ignore = log::CheckHResult(
                    initialized,
                    "QiQiTextService::"
                    "InitializeConfigRegistry");
            } else if (!LoadConfigFromRegistry(
                           config_,
                           &initial_revision,
                           GetActiveConfigRegistrySubKey())) {
                initial_revision = 0;
                QIQI_LOG_ERROR(
                    "IME default configuration "
                    "could not be reloaded after "
                    "registry initialization");
            }
        }
    } else {
        config::Snapshot initial;
        HRESULT read =
            config::CopyCachedSnapshot(
                initial);
        if (read != S_OK) {
            config::ConfigReadRoute route =
                config::ConfigReadRoute::
                    Broker;
            const HRESULT route_result =
                config::
                    QueryProcessConfigReadRoute(
                        route);
            if (FAILED(route_result)) {
                QIQI_LOG_CAT_WARN(
                    log::Keyword::Config,
                    "IME config route query failed "
                    "(route={}, hr=0x{:08X})",
                    config::
                        ConfigReadRouteName(
                            route),
                    gsl::narrow_cast<
                        unsigned long>(
                            route_result));
            }
            if (SUCCEEDED(
                    route_result)) {
                read =
                    route ==
                            config::ConfigReadRoute::
                                Broker
                        ? config::
                            ReadSnapshotFromRegistry(
                                initial)
                        : config::ReadSnapshot(
                              initial);
                QIQI_LOG_CAT_INFO(
                    log::Keyword::Config,
                    "IME local config startup "
                    "read (route={}, "
                    "hr=0x{:08X})",
                    config::
                        ConfigReadRouteName(
                            route),
                    gsl::narrow_cast<
                        unsigned long>(
                            read));
            }
        }
        if (read == S_OK) {
            config_ = std::move(initial.value);
            initial_revision =
                initial.revision;
        } else {
            config_ = {};
            QIQI_LOG_CAT_INFO(
                log::Keyword::Config,
                "IME started with safe default "
                "config; refresh is pending");
        }
    }
    SetSettingsToastCooldown(
        config_.toast_notice_cooldown);
    const HRESULT configured = engine_.ApplyConfig(config_);
    if (!log::CheckHResult(configured, "IME::ApplyCandidateFilters")) {
        if (config_.full_code_practice &&
            !engine_.FullCodeIndexAvailable()) {
            ShowSettingsToast(
                config_.ui_language,
                SettingsToastKind::
                    FullCodeUnavailable);
        } else if (
            config_.character_set_filter !=
                CharacterSetFilter::AllUnicode &&
            !engine_.CharacterSetIndexAvailable()) {
            ShowSettingsToast(
                config_.ui_language,
                SettingsToastKind::
                    CharacterSetUnavailable);
        }
    }
    engine_.SetUserDictPath(GetDefaultUserDictPath());
    engine_.SetPhraseFreqPath(GetDefaultPhraseFreqPath());
    std::ignore = log::CheckHResult(
        InitializeDictionaryFailureNotifications(),
        "IME::InitializeDictionaryFailureNotifications");
    std::ignore = log::CheckHResult(
        dictionary_publish::ConfigureDataBroker(engine_,
            ShouldUseDataBrokerForAuthoritativeWrites(), config_.restricted_app_persistence),
        "IME::ConfigureDataBroker");
    std::ignore = LoadPhraseFrequenciesWithNotice();
    std::ignore = ApplyDynamicEngineSettings();
    KeyProcessResult conversion_update;
    std::ignore = ApplyOutputConversion(conversion_update);
    candidate_ui_ = MakeComObject<CandidateUI>(instance);
    candidate_ui_->SetFontPreferences(GetCandidateFontPreferences(config_));
    candidate_ui_->SetSelectCallback([this](size_t index_in_page) {
        if (index_in_page < 9 && composition_lifecycle_.Context() && engine_.IsComposing()) {
            const ComPtr<ITfContext> target = composition_lifecycle_.Context();
            const AccessPolicy policy = EvaluateContextAccess(target.Get(), true);
            if (!policy.can_input || !engine_.IsComposing()) {
                return;
            }
            const KeyProcessResult res = engine_.CommitCandidate(index_in_page, policy.can_learn, true);
            if (res.action != KeyActionType::PassThrough) {
                ApplyEngineResult(target.Get(), res);
            }
        }
    });
    candidate_ui_->SetPageTurnCallback([this](bool next_page) {
        std::ignore = TurnCandidatePage(composition_lifecycle_.Context().Get(), next_page);
    });
    candidate_ui_->SetActionCallback(
        [this](CandidateUiAction action, size_t index) {
            return HandleCandidateUiAction(action, index);
        });
    candidate_ui_->SetIntegratedKeyDownCallback(
        [this](WPARAM wparam, LPARAM lparam, BOOL* eaten) {
            return HandleIntegratedCandidateKeyDown(
                wparam, lparam, eaten);
        });
    status_bar_ = std::make_unique<StatusBarUI>(instance, [this](LangBarMenuId action_id) {
        HandleLangBarMenuAction(action_id);
    });
    status_bar_->SetPositionChangedCallback([this](POINT new_pos) {
        if (!is_mmc_host_) SaveGlobalStatusBarPosition(new_pos);
    });
    SetUiPresentationEnabled(false);
    LoadExternalDictionaryNextToDll();
    config_registry_sequence_ = initial_revision;
}

QiQiTextService::~QiQiTextService() noexcept {
    UninitConfigAsyncWindow();
    DisconnectPasswordContext();
    if (langbar_btn_) langbar_btn_->Disconnect();
    if (candidate_ui_) {
        candidate_ui_->SetSelectCallback({});
        candidate_ui_->SetPageTurnCallback({});
        candidate_ui_->SetActionCallback({});
        candidate_ui_->SetIntegratedKeyDownCallback({});
        candidate_ui_->ResetIntegrationState();
    }
    if (emoji_ui_) {
        emoji_ui_->SetSelectCallback({});
        emoji_ui_->SetEmojiGroupCallback({});
        emoji_ui_->SetActionCallback({});
    }
    std::ignore = DestroyUIWindows();
}

void QiQiTextService::SetUiPresentationEnabled(bool enabled) noexcept {
    if (candidate_ui_) candidate_ui_->SetPresentationEnabled(enabled);
    if (emoji_ui_) emoji_ui_->SetPresentationEnabled(enabled && emoji_session_.has_value());
    if (status_bar_) status_bar_->SetPresentationEnabled(enabled);
}

bool QiQiTextService::DestroyUIWindows() noexcept {
    SetUiPresentationEnabled(false);
    const bool candidate_destroyed = !candidate_ui_ || candidate_ui_->DestroyPopupWindow();
    const bool emoji_destroyed = !emoji_ui_ || emoji_ui_->DestroyPopupWindow();
    const bool status_destroyed = !status_bar_ || status_bar_->DestroyBarWindow();
    QIQI_LOG_ACT_INFO(
        log::Level::debug,
        log::Keyword::UI,
        &current_lifecycle_activity_,
        "TsfLifecycle(service={}, stage=ui-windows-destroyed, candidate_destroyed={}, emoji_destroyed={}, status_destroyed={})",
        service_log_id_,
        candidate_destroyed,
        emoji_destroyed,
        status_destroyed);
    return candidate_destroyed && emoji_destroyed && status_destroyed;
}

STDMETHODIMP QiQiTextService::Activate(ITfThreadMgr* ptim, TfClientId tid) {
    return ActivateEx(ptim, tid, 0);
}

STDMETHODIMP QiQiTextService::ActivateEx(ITfThreadMgr* ptim, TfClientId tid, DWORD dwFlags) {
    if (!ptim) {
        return E_INVALIDARG;
    }
    if (activating_ || deactivating_ || composition_lifecycle_.IsResettingContext() || preparing_input_context_) {
        QIQI_LOG_CAT_WARN(
            log::Keyword::Lifecycle,
            "ActivateEx: activation during lifecycle transition rejected (hr=0x{:08x})",
            gsl::narrow_cast<unsigned int>(E_UNEXPECTED));
        return E_UNEXPECTED;
    }
    const ComPtr<QiQiTextService> self_holder(this);
    activating_ = true;
    activation_cancelled_ = false;
    profile_deactivated_ = false;
    const auto finish_activation = gsl::finally([this]() noexcept {
        activating_ = false;
        activation_cancelled_ = false;
    });
    composition_lifecycle_.SetActive(false);
    composition_lifecycle_.InvalidateActivation();
    std::ignore = log::EnsureInitialized();
    const GUID act_id = log::CreateActivityId();
    const GUID prev_act = std::exchange(current_lifecycle_activity_, act_id);
    const auto restore_act = gsl::finally([this, prev_act]() noexcept {
        current_lifecycle_activity_ = prev_act;
    });
    thread_mgr_ = ptim;
    client_id_ = tid;
    activate_flags_ = dwFlags;
    engine_.SetChineseMode(
        config_.default_chinese_mode);

    const auto host_filename = GetModuleFilePath(nullptr).filename();
    is_mmc_host_ = _wcsicmp(host_filename.c_str(), L"mmc.exe") == 0;
    const std::string host_exe = WideToUtf8(host_filename.native());
    if (is_mmc_host_) {
        status_bar_->SetContextMenuCallback([this](const LangBarState& state, POINT screen_pt) {
            const ComPtr<QiQiTextService> keep_alive(this);
            const auto activation = composition_lifecycle_.Epoch().activation;
            const auto is_current = [this, activation] {
                return composition_lifecycle_.IsActive() && composition_lifecycle_.Epoch().activation == activation;
            };
            std::ignore = ShowImeContextMenu(state, screen_pt, false, [this, &is_current](LangBarMenuId id) {
                if (!is_current()) return false;
                HandleLangBarMenuAction(id);
                return is_current();
            }, [this] {
                return NativeMenuTarget{.owner = GetMmcMenuOwner(), .follow_owner_monitor = true};
            });
        });
    } else {
        status_bar_->SetContextMenuCallback({});
    }
    QIQI_LOG_ACT_START(
        log::Level::info,
        log::Keyword::Lifecycle,
        &act_id,
        nullptr,
        "QiQiTextService::ActivateEx(version={}, arch={}, host='{}', client_id={}, flags=0x{:x})",
        version::kVersion,
        version::kArch,
        host_exe,
        tid,
        dwFlags);

    const auto cancel_activation = [this, &act_id]() -> HRESULT {
        QIQI_LOG_ACT_STOP(
            log::Level::warn,
            log::Keyword::Lifecycle,
            &act_id,
            "QiQiTextService::ActivateEx cancelled by Deactivate (hr=0x{:08x})",
            gsl::narrow_cast<unsigned int>(E_ABORT));
        activating_ = false;
        std::ignore = log::CheckHResult(Deactivate(), "ActivateEx::Deactivate(cancelled)");
        return E_ABORT;
    };
    if (activation_cancelled_) return cancel_activation();
    const bool sinks_ready = InitThreadMgrEventSink() && !activation_cancelled_ && InitKeyEventSink();
    if (activation_cancelled_) return cancel_activation();
    if (!sinks_ready) {
        QIQI_LOG_ACT_STOP(
            log::Level::err,
            log::Keyword::Lifecycle,
            &act_id,
            "QiQiTextService::ActivateEx failed to initialize TSF event sinks");
        activating_ = false;
        std::ignore = log::CheckHResult(Deactivate(), "ActivateEx::Deactivate(failed)");
        return E_FAIL;
    }
    ITfInputProcessorProfileActivationSink* const profile_notifications = this;
    const bool profile_ready = profile_sink_.Advise(
        thread_mgr_.Get(), IID_ITfInputProcessorProfileActivationSink,
        profile_notifications);
    if (activation_cancelled_) return cancel_activation();
    if (!profile_ready) {
        QIQI_LOG_ERROR("ActivateEx: failed to initialize active language profile notifications");
        activating_ = false;
        std::ignore = log::CheckHResult(Deactivate(), "ActivateEx::Deactivate(profile-sink-failed)");
        return E_FAIL;
    }
    RegisterCompositionDisplayAttributeAtom();
    if (activation_cancelled_) return cancel_activation();
    InitFunctionProvider();
    if (activation_cancelled_) return cancel_activation();
    InitLangBarItem();
    if (activation_cancelled_) return cancel_activation();
    InitCompartmentSinks();
    if (activation_cancelled_) return cancel_activation();
    if (engine_.MappedDictionaryCount() == 0) {
        LoadExternalDictionaryNextToDll();
    }
    if (activation_cancelled_) return cancel_activation();
    composition_lifecycle_.SetActive(true);
    SetUiPresentationEnabled(true);
    if (activation_cancelled_) return cancel_activation();
    SyncTsfCompartments();
    if (activation_cancelled_) return cancel_activation();
    ObserveFocusedPasswordContext();
    if (activation_cancelled_) return cancel_activation();
    QIQI_LOG_ACT_STOP(
        log::Level::debug,
        log::Keyword::Lifecycle,
        &act_id,
        "TsfLifecycle(service={}, stage=activated, activation={}, context={}, client_id={})",
        service_log_id_,
        composition_lifecycle_.Epoch().activation,
        composition_lifecycle_.Epoch().context,
        client_id_);
    return S_OK;
}

STDMETHODIMP QiQiTextService::Deactivate() {
    if (activating_) {
        if (!activation_cancelled_) {
            activation_cancelled_ = true;
            composition_lifecycle_.SetActive(false);
            SetUiPresentationEnabled(false);
            composition_lifecycle_.InvalidateActivation();
            QIQI_LOG_ACT_INFO(
                log::Level::debug,
                log::Keyword::Lifecycle,
                &current_lifecycle_activity_,
                "TsfLifecycle(service={}, stage=activation-cancel-requested, activation={})",
                service_log_id_, composition_lifecycle_.Epoch().activation);
        }
        // Let the in-flight registration publish its ownership before teardown.
        return S_OK;
    }
    if (deactivating_) {
        QIQI_LOG_ACT_INFO(
            log::Level::debug,
            log::Keyword::Lifecycle,
            &current_lifecycle_activity_,
            "TsfLifecycle(service={}, stage=deactivate-reentrant, activation={}, context={})",
            service_log_id_,
            composition_lifecycle_.Epoch().activation,
            composition_lifecycle_.Epoch().context);
        return S_OK;
    }
    deactivating_ = true;
    const GUID act_id = log::CreateActivityId();
    const GUID prev_act = std::exchange(current_lifecycle_activity_, act_id);
    const auto finish_deactivation = gsl::finally([this, prev_act]() noexcept {
        current_lifecycle_activity_ = prev_act;
        deactivating_ = false;
    });
    composition_lifecycle_.SetActive(false);
    SetUiPresentationEnabled(false);
    composition_lifecycle_.InvalidateActivation();
    QIQI_LOG_ACT_START(
        log::Level::debug,
        log::Keyword::Lifecycle,
        &act_id,
        &prev_act,
        "TsfLifecycle(service={}, stage=deactivate-begin, activation={}, context={}, has_composition={})",
        service_log_id_,
        composition_lifecycle_.Epoch().activation,
        composition_lifecycle_.Epoch().context,
        composition_lifecycle_.Composition() != nullptr);
    QIQI_LOG_ACT_INFO(
        log::Level::info,
        log::Keyword::Lifecycle,
        &act_id,
        "QiQiTextService::Deactivate(client_id={})",
        client_id_);
    ResetCompositionForInputMethodSwitch();
    emoji_catalog_load_.reset();
    if (status_bar_) {
        status_bar_->Show(false);
    }
    const bool windows_destroyed = DestroyUIWindows();
    const HRESULT persistence_flushed =
        engine_.FlushDataPersistence();
    std::ignore =
        log::CheckHResult(
            persistence_flushed,
            "QiQiTextService::Deactivate::FlushDataPersistence");

    UninitCompartmentSinks();
    UninitLangBarItem();
    UninitFunctionProvider();
    UninitKeyEventSink();
    profile_sink_.Reset();
    thread_mgr_sink_.Reset();

    thread_mgr_.Reset();
    client_id_ = TF_CLIENTID_NULL;
    activate_flags_ = 0;
    engine_.ClearExternalDictionaries();
    QIQI_LOG_ACT_STOP(
        log::Level::debug,
        log::Keyword::Lifecycle,
        &act_id,
        "TsfLifecycle(service={}, stage=deactivate-local-complete, activation={}, context={}, cleanup_registry_slots={})",
        service_log_id_,
        composition_lifecycle_.Epoch().activation,
        composition_lifecycle_.Epoch().context,
        composition_lifecycle_.Cleanups().TrackedCount());
    if (!windows_destroyed) {
        return E_FAIL;
    }
    return persistence_flushed;
}

bool QiQiTextService::InitThreadMgrEventSink() noexcept {
    ITfThreadMgrEventSink* sink = this;
    if (!thread_mgr_sink_.Advise(
            thread_mgr_.Get(),
            IID_ITfThreadMgrEventSink,
            sink)) {
        QIQI_LOG_ERROR("InitThreadMgrEventSink: Advise(IID_ITfThreadMgrEventSink) failed");
        return false;
    }
    return true;
}

bool QiQiTextService::InitKeyEventSink() {
    key_event_sink_registered_ = false;
    registered_preserved_keys_.clear();
    if (!thread_mgr_ || client_id_ == TF_CLIENTID_NULL) {
        return false;
    }
    ITfKeyEventSink* const sink = this;
    ComPtr<ITfKeystrokeMgr> key_mgr;
    if (!log::CheckHResult(thread_mgr_.As(&key_mgr),
                          "InitKeyEventSink::QueryInterface(ITfKeystrokeMgr)", log::Level::err) || !key_mgr) {
        return false;
    }
    if (activation_cancelled_) return false;
    const HRESULT hr = key_mgr->AdviseKeyEventSink(client_id_, sink, TRUE);
    if (FAILED(hr)) {
        QIQI_LOG_ERROR("InitKeyEventSink: AdviseKeyEventSink failed (hr=0x{:08x})",
                       gsl::narrow_cast<unsigned int>(hr));
        return false;
    }
    key_event_sink_registered_ = true;
    if (activation_cancelled_) return false;

    for (const auto& def : kPreservedKeys) {
        std::ignore = RegisterPreservedKey(*key_mgr.Get(), *def.guid, {def.vkey, def.modifiers}, def.desc);
        if (activation_cancelled_) return false;
    }
    return true;
}

HRESULT QiQiTextService::RegisterPreservedKey(ITfKeystrokeMgr& manager, REFGUID guid,
    const TF_PRESERVEDKEY& key, const wchar_t* description) {
    registered_preserved_keys_.reserve(registered_preserved_keys_.size() + 1);
    const auto activation = composition_lifecycle_.Epoch().activation;
    const HRESULT result = manager.PreserveKey(client_id_, guid, &key, description,
        gsl::narrow_cast<ULONG>(std::wcslen(description)));
    if (FAILED(result)) {
        QIQI_LOG_WARN("InitKeyEventSink: PreserveKey(vkey=0x{:02X}, mod=0x{:X}) {} (hr=0x{:08x})",
            key.uVKey, key.uModifiers, result == TF_E_ALREADY_EXISTS ?
                "already registered; skipping ownership" : "failed", gsl::narrow_cast<unsigned int>(result));
        return result;
    }
    if (!key_event_sink_registered_ || activation != composition_lifecycle_.Epoch().activation) {
        std::ignore = log::CheckHResult(manager.UnpreserveKey(guid, &key), "PreserveKey::RetireStaleRegistration");
        return E_ABORT;
    }
    registered_preserved_keys_.push_back({guid, key});
    return S_OK;
}

bool QiQiTextService::EmojiHotkeyRegistered() const noexcept {
    return std::ranges::any_of(registered_preserved_keys_, [](const RegisteredPreservedKey& entry) noexcept {
        return IsEqualGUID(entry.guid, kGuidPreservedKeyOpenEmoji) != FALSE;
    });
}

void QiQiTextService::SyncEmojiHotkey() {
    if (!key_event_sink_registered_ || !thread_mgr_) return;
    const bool desired = config_.enable_emoji && config_.emoji_hotkey_enabled &&
        (activate_flags_ & TF_TMAE_UIELEMENTENABLEDONLY) == 0;
    if (emoji_hotkey_requested_ == desired) return;
    emoji_hotkey_requested_ = desired;
    if (EmojiHotkeyRegistered() == desired) return;
    const auto activation = composition_lifecycle_.Epoch().activation;
    const auto thread = thread_mgr_;
    ComPtr<ITfKeystrokeMgr> manager;
    const HRESULT queried = thread.As(&manager);
    if (!log::CheckHResult(queried, "EmojiHotkey::QueryInterface") || !manager ||
        !key_event_sink_registered_ || activation != composition_lifecycle_.Epoch().activation) return;
    if (desired) {
        const HRESULT result = RegisterPreservedKey(*manager.Get(), kGuidPreservedKeyOpenEmoji,
            kEmojiPreservedKey, L"Emoji");
        if (FAILED(result) && result != E_ABORT) {
            ShowSettingsToast(config_.ui_language, SettingsToastKind::EmojiHotkeyUnavailable);
        }
    } else {
        const HRESULT result = manager->UnpreserveKey(kGuidPreservedKeyOpenEmoji, &kEmojiPreservedKey);
        if (log::CheckHResult(result, "EmojiHotkey::UnpreserveKey") &&
            activation == composition_lifecycle_.Epoch().activation) {
            std::erase_if(registered_preserved_keys_, [](const RegisteredPreservedKey& entry) noexcept {
                return IsEqualGUID(entry.guid, kGuidPreservedKeyOpenEmoji) != FALSE;
            });
        }
    }
}

void QiQiTextService::UninitKeyEventSink() {
    caps_lock_press_handled_ = false;
    emoji_hotkey_requested_ = false;
    if (!key_event_sink_registered_ && registered_preserved_keys_.empty()) {
        return;
    }
    const auto registered_keys = std::move(registered_preserved_keys_);
    registered_preserved_keys_.clear();
    const bool had_key_event_sink = std::exchange(key_event_sink_registered_, false);
    if (!thread_mgr_ || client_id_ == TF_CLIENTID_NULL) {
        QIQI_LOG_WARN("UninitKeyEventSink: missing thread manager or client ID (preserved_keys={}, key_sink={})",
                      registered_keys.size(), had_key_event_sink);
        return;
    }
    ComPtr<ITfKeystrokeMgr> key_mgr;
    if (!log::CheckHResult(thread_mgr_.As(&key_mgr), "UninitKeyEventSink::QueryInterface(ITfKeystrokeMgr)") ||
        !key_mgr) {
        return;
    }
    for (const auto& entry : registered_keys) {
        const HRESULT unpreserve_hr = key_mgr->UnpreserveKey(entry.guid, &entry.key);
        if (FAILED(unpreserve_hr)) {
            QIQI_LOG_WARN("UninitKeyEventSink: UnpreserveKey(vkey=0x{:02X}, mod=0x{:X}) failed (hr=0x{:08x})",
                          entry.key.uVKey, entry.key.uModifiers, gsl::narrow_cast<unsigned int>(unpreserve_hr));
        }
    }
    if (had_key_event_sink) {
        std::ignore = log::CheckHResult(key_mgr->UnadviseKeyEventSink(client_id_),
                                       "UninitKeyEventSink::UnadviseKeyEventSink");
    }
}

void QiQiTextService::RegisterCompositionDisplayAttributeAtom() {
    display_attribute_atom_ = detail::RegisterCompositionDisplayAttributeAtom();
}

void QiQiTextService::InitFunctionProvider() {
    if (!thread_mgr_ || client_id_ == TF_CLIENTID_NULL) {
        return;
    }
    ComPtr<ITfSourceSingle> source_single;
    if (log::CheckHResult(thread_mgr_.As(&source_single),
                         "InitFunctionProvider::QueryInterface(ITfSourceSingle)") && source_single && !activation_cancelled_) {
        ITfFunctionProvider* const provider = this;
        const HRESULT hr =
            source_single->AdviseSingleSink(client_id_, IID_ITfFunctionProvider, provider);
        function_provider_registered_ = log::CheckHResult(
            hr,
            "InitFunctionProvider::AdviseSingleSink(IID_ITfFunctionProvider)");
        QIQI_LOG_CAT_DEBUG(
            log::Keyword::Lifecycle,
            "SearchIntegration(service={}, stage=provider-register, client_id={}, flags=0x{:x}, registered={}, hr=0x{:08x})",
            service_log_id_, client_id_, activate_flags_,
            function_provider_registered_, gsl::narrow_cast<unsigned int>(hr));
    }
}

void QiQiTextService::UninitFunctionProvider() {
    if (!function_provider_registered_ || !thread_mgr_ || client_id_ == TF_CLIENTID_NULL) {
        return;
    }
    ComPtr<ITfSourceSingle> source_single;
    if (log::CheckHResult(thread_mgr_.As(&source_single),
                         "UninitFunctionProvider::QueryInterface(ITfSourceSingle)") && source_single) {
        std::ignore = log::CheckHResult(
            source_single->UnadviseSingleSink(client_id_, IID_ITfFunctionProvider),
            "UninitFunctionProvider::UnadviseSingleSink(IID_ITfFunctionProvider)");
    }
    function_provider_registered_ = false;
}

#pragma warning(push)
#pragma warning(disable : 26447) // COM vtable methods report failures through HRESULT.
QiQiTextService::FocusedContextWindow QiQiTextService::GetFocusedContextWindow() const noexcept {
    const auto manager = thread_mgr_;
    if (!manager) return {.stage = "no-thread-manager", .result = S_FALSE};
    ComPtr<ITfDocumentMgr> document;
    HRESULT result = manager->GetFocus(&document);
    if (FAILED(result) || !document) return {.stage = "GetFocus", .result = result};
    ComPtr<ITfContext> context;
    result = document->GetTop(&context);
    if (FAILED(result) || !context) return {.stage = "GetTop", .result = result};
    ComPtr<ITfContextView> view;
    result = context->GetActiveView(&view);
    if (FAILED(result) || !view) return {.stage = "GetActiveView", .result = result};
    HWND window = nullptr;
    result = view->GetWnd(&window);
    return {.window = SUCCEEDED(result) ? window : nullptr, .stage = "GetWnd", .result = result};
}
#pragma warning(pop)

HWND QiQiTextService::GetMmcMenuOwner() const noexcept {
    const auto context = GetFocusedContextWindow();
    const HWND foreground = ::GetForegroundWindow();
    const HWND active = ::GetActiveWindow();
    const auto owners = ResolveMmcPopupOwners(context.window, active, foreground);
    if (!owners.menu || !owners.has_context_root) {
        const char* outcome = !owners.toolbar ? "no-console-root"
            : !owners.menu ? "no-interactive-menu-owner" : "fallback";
        QIQI_LOG_CAT_DEBUG(log::Keyword::UI,
            "MmcPopupOwner(target=menu, outcome={}, context_stage={}, context_hr=0x{:08x}, context_window={})",
            outcome, context.stage,
            gsl::narrow_cast<unsigned int>(context.result), context.window != nullptr);
    }
    return owners.menu;
}

HWND QiQiTextService::GetLangBarMenuOwner() const noexcept {
    if (is_mmc_host_) return GetMmcMenuOwner();
    const HWND context = GetFocusedContextWindow().window;
    if (IsWindowOnCurrentThread(context)) return context;
    const HWND foreground = ::GetForegroundWindow();
    return IsWindowOnCurrentThread(foreground) ? foreground : nullptr;
}

void QiQiTextService::InitLangBarItem() {
    if (!thread_mgr_) {
        return;
    }
    if (langbar_btn_) langbar_btn_->Disconnect();
    langbar_btn_ = MakeComObject<LangBarButton>(
        [this](LangBarMenuId action_id) {
            const ComPtr<QiQiTextService> self_holder(this);
            HandleLangBarMenuAction(action_id);
        },
        [this]() -> HWND {
            const ComPtr<QiQiTextService> self_holder(this);
            return GetLangBarMenuOwner();
        },
        is_mmc_host_ ? LangBarButton::PopupMode::Native : LangBarButton::PopupMode::Themed);
    ComPtr<ITfLangBarItemMgr> lb_mgr;
    HRESULT hr = thread_mgr_.As(&lb_mgr);
    if (SUCCEEDED(hr) && !lb_mgr) hr = E_UNEXPECTED;
    QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
        "LangBarRegistration(service={}, item={}, stage=query-add, hr=0x{:08x})",
        service_log_id_, langbar_btn_->LogId(), gsl::narrow_cast<unsigned int>(hr));
    if (log::CheckHResult(hr, "InitLangBarItem::QueryInterface(ITfLangBarItemMgr)") &&
        lb_mgr && !activation_cancelled_) {
        hr = lb_mgr->AddItem(langbar_btn_.Get());
        langbar_item_added_ = log::CheckHResult(hr, "InitLangBarItem::AddItem");
        QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
            "LangBarRegistration(service={}, item={}, stage=add, hr=0x{:08x}, added={}, cancelled={})",
            service_log_id_, langbar_btn_->LogId(), gsl::narrow_cast<unsigned int>(hr),
            langbar_item_added_, activation_cancelled_);
        if (langbar_item_added_ && !activation_cancelled_) {
            std::ignore = log::CheckHResult(langbar_btn_->Show(TRUE), "InitLangBarItem::Show");
        }
    }
}

void QiQiTextService::UninitLangBarItem() {
    if (langbar_btn_) langbar_btn_->Disconnect();
    if (!langbar_item_added_ || !thread_mgr_ || !langbar_btn_) {
        return;
    }
    ComPtr<ITfLangBarItemMgr> lb_mgr;
    HRESULT hr = thread_mgr_.As(&lb_mgr);
    if (SUCCEEDED(hr) && !lb_mgr) hr = E_UNEXPECTED;
    QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
        "LangBarRegistration(service={}, item={}, stage=query-remove, hr=0x{:08x})",
        service_log_id_, langbar_btn_->LogId(), gsl::narrow_cast<unsigned int>(hr));
    if (log::CheckHResult(hr, "UninitLangBarItem::QueryInterface(ITfLangBarItemMgr)") && lb_mgr) {
        hr = lb_mgr->RemoveItem(langbar_btn_.Get());
        std::ignore = log::CheckHResult(hr, "UninitLangBarItem::RemoveItem");
        QIQI_LOG_ACT_INFO(log::Level::debug, log::Keyword::UI, &current_lifecycle_activity_,
            "LangBarRegistration(service={}, item={}, stage=remove, hr=0x{:08x}, remove_succeeded={})",
            service_log_id_, langbar_btn_->LogId(), gsl::narrow_cast<unsigned int>(hr), SUCCEEDED(hr));
    }
    langbar_item_added_ = false;
}

STDMETHODIMP QiQiTextService::OnActivated(
    DWORD type, LANGID /*language*/, REFCLSID clsid, REFGUID category,
    REFGUID profile, HKL /*layout*/, DWORD flags) {
    if (type != TF_PROFILETYPE_INPUTPROCESSOR && type != TF_PROFILETYPE_KEYBOARDLAYOUT) return S_OK;
    if (type == TF_PROFILETYPE_INPUTPROCESSOR && !IsEqualGUID(category, GUID_TFCAT_TIP_KEYBOARD)) return S_OK;
    const bool own_profile = type == TF_PROFILETYPE_INPUTPROCESSOR &&
        IsEqualCLSID(clsid, kClsidQiQiTextService) && IsEqualGUID(profile, kGuidProfileWubi86);
    const bool activated = (flags & TF_IPSINK_FLAG_ACTIVE) != 0;
    if (!own_profile && !activated) return S_OK;
    const bool selected = own_profile && activated;
    const ComPtr<QiQiTextService> self_holder(this);
    if (activating_) return selected ? S_OK : Deactivate();
    if (deactivating_ || !thread_mgr_ || client_id_ == TF_CLIENTID_NULL) return S_OK;
    if (selected) {
        if (!profile_deactivated_) return S_OK;
        QIQI_LOG_ACT_INFO(
            log::Level::info,
            log::Keyword::Lifecycle,
            &current_lifecycle_activity_,
            "TsfLifecycle(service={}, stage=profile-selected, type={}, active={})",
            service_log_id_, type, activated);
        profile_deactivated_ = false;
        composition_lifecycle_.SetActive(true);
        SetUiPresentationEnabled(true);
        SyncTsfCompartments();
        if (composition_lifecycle_.IsActive()) ObserveFocusedPasswordContext();
    } else {
        if (profile_deactivated_ || !composition_lifecycle_.IsActive()) return S_OK;
        QIQI_LOG_ACT_INFO(
            log::Level::info,
            log::Keyword::Lifecycle,
            &current_lifecycle_activity_,
            "TsfLifecycle(service={}, stage=profile-deactivated, type={}, active={})",
            service_log_id_, type, activated);
        profile_deactivated_ = true;
        composition_lifecycle_.SetActive(false);
        composition_lifecycle_.InvalidateActivation();
        SetUiPresentationEnabled(false);
        if (status_bar_) status_bar_->Show(false);
        ResetCompositionForInputMethodSwitch();
    }
    return S_OK;
}

// ITfThreadMgrEventSink
STDMETHODIMP QiQiTextService::OnInitDocumentMgr(ITfDocumentMgr* /*pdim*/) noexcept {
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnUninitDocumentMgr(ITfDocumentMgr* pdim) {
    if (pdim && pdim == password_document_) DisconnectPasswordContext();
    const bool related = composition_lifecycle_.IsActive() && MatchesCompositionDocument(pdim, composition_lifecycle_);
    QIQI_LOG_ACT_INFO(
        log::Level::debug,
        log::Keyword::Lifecycle,
        &current_lifecycle_activity_,
        "TsfLifecycle(service={}, stage=document-uninit, related={})",
        service_log_id_,
        related);
    if (related) {
        composition_lifecycle_.Cleanups().MarkContextRemoved(composition_lifecycle_.Context().Get(), current_lifecycle_activity_);
        ResetCompositionAndUI(false);
    }
    return S_OK;
}

bool QiQiTextService::ReconcileDocumentTarget(ITfDocumentMgr* document, std::string_view source) {
    return ReconcileCompositionDocumentTarget(
        document, source, composition_lifecycle_, service_log_id_, current_lifecycle_activity_,
        [this] { ResetCompositionAndUI(true, UnfinishedInputCleanupMode()); },
        [this](EditSessionTicket ticket) noexcept { return IsEditSessionCurrent(ticket); });
}

bool QiQiTextService::CanShowStatusBar(HWND& popup_owner, HWND foreground) const {
    popup_owner = nullptr;
    const auto manager = thread_mgr_;
    if (!manager) return false;
    if (is_mmc_host_) {
        popup_owner = ResolveMmcConsoleRoot(foreground);
        return popup_owner != nullptr;
    }
    BOOL focused = FALSE;
    const HRESULT hr = manager->IsThreadFocus(&focused);
    return log::CheckHResult(hr, "Status bar: ITfThreadMgr::IsThreadFocus") && focused;
}

void QiQiTextService::RefreshStatusBarAfterFocusChange(bool has_document_or_key_focus, HWND foreground) {
    if (!status_bar_) return;
    const auto revision = focus_revision_;
    const auto activation = composition_lifecycle_.Epoch().activation;
    HWND popup_owner = nullptr;
    const bool show = config_.show_status_bar && (has_document_or_key_focus || is_mmc_host_) &&
        CanShowStatusBar(popup_owner, foreground);
    if (composition_lifecycle_.IsActive() && revision == focus_revision_ &&
        activation == composition_lifecycle_.Epoch().activation) {
        if (is_mmc_host_ && status_bar_->IsVisible() != show) {
            QIQI_LOG_CAT_DEBUG(log::Keyword::UI,
                "MmcStatusBarFocus(show={}, tsf_focus={}, console_foreground={})",
                show, has_document_or_key_focus, popup_owner != nullptr);
        }
        status_bar_->Show(show, popup_owner);
    }
}

void QiQiTextService::HandleFocusChanged(bool has_focus, FocusNotificationSource source) {
    if (!composition_lifecycle_.IsActive()) return;
    const uint64_t focus_revision = ++focus_revision_;
    using Clock = std::chrono::steady_clock;
    static std::atomic<uint64_t> focus_log_sequence{0};
    const GUID focus_act_id = log::CreateActivityId();
    const GUID prev_act = std::exchange(current_lifecycle_activity_, focus_act_id);
    const auto metric_mode = has_focus ? metrics::Mode::FocusGained : metrics::Mode::FocusLost;
    const auto metric_source = source == FocusNotificationSource::ThreadManager
        ? metrics::Source::ThreadManager : metrics::Source::KeyEvent;
    metrics::Scope focus_metric(metrics::Metric::FocusTotal, service_log_id_, metric_mode, metric_source);
    focus_metric.SetActivity(focus_act_id, prev_act);
    const auto current_outcome = [&]() noexcept {
        if (!composition_lifecycle_.IsActive()) return metrics::Outcome::Cancelled;
        return focus_revision == focus_revision_ ? metrics::Outcome::Success : metrics::Outcome::Stale;
    };
    const auto set_result = [&](metrics::Scope& scope, const ReloadResult& result) noexcept {
        auto outcome = current_outcome();
        if (outcome == metrics::Outcome::Success && !result.succeeded) outcome = metrics::Outcome::Failure;
        scope.SetOutcome(outcome, FAILED(result.error) ? metrics::ErrorDomain::HResult : metrics::ErrorDomain::None,
            FAILED(result.error) ? gsl::narrow_cast<uint32_t>(result.error) : 0);
    };
    ReloadResult result;
    const bool measure = log::ShouldLog(log::Level::debug, log::Keyword::Lifecycle);
    const auto started = measure ? Clock::now() : Clock::time_point{};
    const uint64_t event_id = measure ? focus_log_sequence.fetch_add(1, std::memory_order_relaxed) + 1 : 0;
    const bool same_state = has_logged_focus_state_ && last_logged_focus_state_ == has_focus;
    if (measure) {
        has_logged_focus_state_ = true;
        last_logged_focus_state_ = has_focus;
    }
    int64_t reload_ns = 0;
    int64_t position_ns = 0;
    bool position_changed = false;
    bool completed = false;
    const auto trace_focus = gsl::finally([&]() noexcept {
        current_lifecycle_activity_ = prev_act;
        if (measure) {
            const auto total_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - started).count();
            QIQI_LOG_ACT_STOP(
                log::Level::debug,
                log::Keyword::Lifecycle,
                &focus_act_id,
                "FocusPerformance(id={}, source={}, has_focus={}, same_state={}, reload_checked={}, "
                "reload_ns={}, position_ns={}, total_ns={}, position_changed={}, completed={})",
                event_id,
                source == FocusNotificationSource::ThreadManager ? "thread-manager" : "key-event",
                has_focus,
                same_state,
                has_focus,
                reload_ns,
                position_ns,
                total_ns,
                position_changed,
                completed);
        }
    });
    if (!has_focus) {
        caps_lock_press_handled_ = false;
        DisconnectPasswordContext();
        ResetCompositionAndUI(true, UnfinishedInputCleanupMode());
        if (current_outcome() != metrics::Outcome::Success) {
            set_result(focus_metric, result);
            return;
        }
    } else {
        const auto reload_started = measure ? Clock::now() : Clock::time_point{};
        {
            metrics::Scope reload_metric(metrics::Metric::FocusReload, service_log_id_,
                metric_mode, metric_source, focus_metric.OperationId());
            reload_metric.SetActivity(focus_act_id, prev_act);
            result = ReloadConfigIfModified(event_id);
            set_result(reload_metric, result);
        }
        if (current_outcome() != metrics::Outcome::Success) {
            set_result(focus_metric, result);
            return;
        }
        const auto reload_finished = measure ? Clock::now() : Clock::time_point{};
        {
            metrics::Scope position_metric(metrics::Metric::FocusPosition, service_log_id_,
                metric_mode, metric_source, focus_metric.OperationId());
            position_metric.SetActivity(focus_act_id, prev_act);
            ReloadResult position_result;
            position_result.Observe(SyncStatusBarPositionFromGlobalCompartment(&position_changed));
            set_result(position_metric, position_result);
            if (!position_result.succeeded) result.Fail(position_result.error);
        }
        if (current_outcome() != metrics::Outcome::Success) {
            set_result(focus_metric, result);
            return;
        }
        if (measure) {
            reload_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(reload_finished - reload_started).count();
            position_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - reload_finished).count();
        }
    }
    RefreshStatusBarAfterFocusChange(has_focus, is_mmc_host_ ? ::GetForegroundWindow() : nullptr);
    completed = true;
    set_result(focus_metric, result);
}

STDMETHODIMP QiQiTextService::OnSetFocus(ITfDocumentMgr* pdimFocus, ITfDocumentMgr* /*pdimPrevFocus*/) {
    if (!composition_lifecycle_.IsActive()) return S_OK;
    const auto focus_revision = focus_revision_;
    if (!ReconcileDocumentTarget(pdimFocus, "focus")) return S_OK;
    if (!composition_lifecycle_.IsActive() || focus_revision != focus_revision_) return S_OK;
    HandleFocusChanged(pdimFocus != nullptr, FocusNotificationSource::ThreadManager);
    if (!composition_lifecycle_.IsActive() || focus_revision_ != focus_revision + 1) return S_OK;
    DisconnectPasswordContext();
    if (!composition_lifecycle_.IsActive() || focus_revision_ != focus_revision + 1) return S_OK;
    ObservePasswordDocument(pdimFocus);
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnPushContext(ITfContext* pic) {
    if (!composition_lifecycle_.IsActive() || !pic) return S_OK;
    const bool observe_password = password_document_ != nullptr;
    const auto context = composition_lifecycle_.Context();
    const bool reconcile_composition = context && pic != context.Get();
    if (!observe_password && !reconcile_composition) return S_OK;
    const uint64_t revision = password_context_revision_;
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context.Get()};
    ComPtr<ITfDocumentMgr> document;
    const HRESULT hr = pic->GetDocumentMgr(&document);
    if (observe_password && !IsPasswordObservationCurrent(revision)) return S_OK;
    if (!log::CheckHResult(hr, "OnPushContext::GetDocumentMgr") || !document) {
        if (reconcile_composition) {
            QIQI_LOG_ACT_INFO(
                log::Level::debug,
                log::Keyword::Lifecycle,
                &current_lifecycle_activity_,
                "TsfLifecycle(service={}, stage=context-push-unresolved)",
                service_log_id_);
        }
        return S_OK;
    }
    if (observe_password && document.Get() == password_document_) {
        ObservePasswordDocument(document.Get());
    }
    if (!reconcile_composition || !IsEditSessionCurrent(ticket)) return S_OK;
    const bool related = MatchesCompositionDocument(document.Get(), composition_lifecycle_);
    QIQI_LOG_ACT_INFO(
        log::Level::debug,
        log::Keyword::Lifecycle,
        &current_lifecycle_activity_,
        "TsfLifecycle(service={}, stage=context-push, related={})",
        service_log_id_,
        related);
    if (related) std::ignore = ReconcileDocumentTarget(document.Get(), "push");
    return S_OK;
}

STDMETHODIMP QiQiTextService::OnPopContext(ITfContext* pic) {
    const ComPtr<ITfDocumentMgr> password_document(
        pic && pic == password_context_.Get() ? password_document_ : nullptr);
    const uint64_t password_revision = password_context_revision_ + 1;
    if (password_document) DisconnectPasswordContext();
    if (pic) composition_lifecycle_.Cleanups().MarkContextRemoved(pic, current_lifecycle_activity_);
    const bool current = composition_lifecycle_.IsActive() && pic && pic == composition_lifecycle_.Context().Get();
    const bool preparing = composition_lifecycle_.IsActive() && pic && pic == preparing_input_context_.Get();
    QIQI_LOG_ACT_INFO(
        log::Level::debug,
        log::Keyword::Lifecycle,
        &current_lifecycle_activity_,
        "TsfLifecycle(service={}, stage=context-pop, current={}, preparing={})",
        service_log_id_,
        current,
        preparing);
    if (current) {
        ResetCompositionAndUI(false);
    } else if (preparing) {
        composition_lifecycle_.InvalidateContext();
    }
    if (password_document && IsPasswordObservationCurrent(password_revision) && !password_context_) {
        ObservePasswordDocument(password_document.Get());
    }
    return S_OK;
}

// ITfFunctionProvider
STDMETHODIMP QiQiTextService::GetType(GUID* pguid) noexcept {
    if (!pguid) {
        return E_INVALIDARG;
    }
    *pguid = kClsidQiQiTextService;
    return S_OK;
}

STDMETHODIMP QiQiTextService::GetDescription(BSTR* pbstrDesc) noexcept {
    return CopyToBstr(kTextServiceDesc, pbstrDesc);
}

STDMETHODIMP QiQiTextService::GetFunction(REFGUID rguid, REFIID riid, IUnknown** ppunk) noexcept {
    HRESULT hr = E_INVALIDARG;
    if (ppunk) {
        *ppunk = nullptr;
        hr = IsEqualGUID(rguid, GUID_NULL) || IsEqualGUID(rguid, kClsidQiQiTextService)
            ? QueryInterface(riid, reinterpret_cast<void**>(ppunk))
            : E_NOINTERFACE;
    }
    QIQI_LOG_CAT_DEBUG(
        log::Keyword::Input,
        "SearchIntegration(service={}, stage=get-function, function_null={}, function_service={}, "
        "function_data1=0x{:08x}, iid_data1=0x{:08x}, search_provider={}, linguistic_alternates={}, hr=0x{:08x})",
        service_log_id_, IsEqualGUID(rguid, GUID_NULL) != FALSE,
        IsEqualGUID(rguid, kClsidQiQiTextService) != FALSE, rguid.Data1, riid.Data1,
        IsEqualGUID(riid, IID_ITfFnSearchCandidateProvider) != FALSE,
        IsEqualGUID(riid, IID_ITfFnGetLinguisticAlternates) != FALSE,
        gsl::narrow_cast<unsigned int>(hr));
    return hr;
}

STDMETHODIMP QiQiTextService::GetLayout(TKBLayoutType* type, WORD* layout_id) noexcept {
    if (!type || !layout_id) {
        std::ignore = log::CheckHResult(E_POINTER, "TouchKeyboardLayout::GetLayout");
        return E_POINTER;
    }
    *type = TKBLT_OPTIMIZED;
    *layout_id = TKBL_OPT_SIMPLIFIED_CHINESE_PINYIN;
    QIQI_LOG_CAT_INFO(log::Keyword::Input,
        "TouchKeyboardLayout(version={}, service={}, type=optimized, id=0x{:04x})",
        version::kFullVersion, service_log_id_, *layout_id);
    return S_OK;
}

STDMETHODIMP QiQiTextService::GetSearchCandidates(
    BSTR query, BSTR application_id, ITfCandidateList** candidates) noexcept {
    size_t query_length = 0;
    const auto finish = [this, query, application_id, &query_length](
                            HRESULT hr, size_t count = 0) noexcept {
        QIQI_LOG_CAT_DEBUG(
            log::Keyword::Input,
            "SearchIntegration(service={}, stage=get-search-candidates, query_present={}, "
            "query_length={}, application_id_present={}, candidate_count={}, hr=0x{:08x})",
            service_log_id_, query != nullptr, query_length,
            application_id != nullptr, count, gsl::narrow_cast<unsigned int>(hr));
        return hr;
    };
    if (!candidates) return finish(E_INVALIDARG);
    *candidates = nullptr;
    if (!query) return finish(S_FALSE);
    query_length = gsl::narrow_cast<size_t>(::SysStringLen(query));
    const std::wstring_view code(query, query_length);
    if (code.empty()) return finish(S_FALSE);
    try {
        auto results = engine_.LookupOutputCandidates(code);
        const size_t count = results.size();
        const HRESULT hr = CreateSearchCandidateList(
            std::move(results), candidates);
        return finish(hr, SUCCEEDED(hr) ? count : 0);
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "QiQiTextService::GetSearchCandidates allocation failed (hr=0x{:08x})",
            gsl::narrow_cast<unsigned int>(E_OUTOFMEMORY));
        return finish(E_OUTOFMEMORY);
    }
}

STDMETHODIMP QiQiTextService::SetResult(
    BSTR query, BSTR application_id, BSTR result) noexcept {
    const HRESULT hr = query && result ? E_NOTIMPL : E_INVALIDARG;
    QIQI_LOG_CAT_DEBUG(
        log::Keyword::Input,
        "SearchIntegration(service={}, stage=set-result, query_present={}, application_id_present={}, "
        "result_present={}, feedback_applied=false, hr=0x{:08x})",
        service_log_id_, query != nullptr, application_id != nullptr,
        result != nullptr, gsl::narrow_cast<unsigned int>(hr));
    return hr;
}

bool QiQiTextService::TurnCandidatePage(const ITfContext* context, bool next) {
    if (RoutesEmojiInput(context)) {
        if (!emoji_session_->TurnPage(next)) return false;
        RefreshEmojiSession();
        return true;
    }
    const ComPtr<ITfContext> target = composition_lifecycle_.Context();
    const EditSessionTicket ticket{composition_lifecycle_.Epoch(), context};
    if (!target || !composition_lifecycle_.IsCurrent(ticket) || !engine_.IsComposing()) return false;
    const AccessPolicy policy = EvaluateContextAccess(target.Get(), true);
    if (!policy.can_input || !composition_lifecycle_.IsCurrent(ticket) || !engine_.IsComposing()) return false;
    KeyProcessResult result = engine_.ProcessKey(
        next ? VK_NEXT : VK_PRIOR, false, false, false, false, policy.can_learn, true);
    if (result.action == KeyActionType::PassThrough) return false;
    result.metric_parent_operation_id = engine_.MetricOperationId();
    result.metric_activity_id = engine_.MetricActivityId();
    ApplyEngineResult(target.Get(), result);
    return true;
}

HRESULT QiQiTextService::HandleCandidateUiAction(
    CandidateUiAction action, size_t index) {
    const ComPtr<ITfContext> context = composition_lifecycle_.Context();
    if (!context || !composition_lifecycle_.IsActive() ||
        !engine_.IsComposing()) {
        return E_ILLEGAL_METHOD_CALL;
    }
    const AccessPolicy policy = EvaluateContextAccess(context.Get(), true);
    if (!policy.can_input) return E_ACCESSDENIED;

    KeyProcessResult result;
    switch (action) {
    case CandidateUiAction::SetSelection:
        result = engine_.SelectCandidate(index);
        break;
    case CandidateUiAction::Finalize:
        if (engine_.AllCandidates().empty()) return S_FALSE;
        result = engine_.CommitCandidate(
            engine_.SelectedInPage(), policy.can_learn, true);
        break;
    case CandidateUiAction::Abort:
        result = engine_.ProcessKey(
            VK_ESCAPE, false, false, false, false,
            policy.can_learn, true);
        break;
    case CandidateUiAction::FinalizeExact:
        result = engine_.CommitExactComposition();
        break;
    default:
        return E_INVALIDARG;
    }
    if (result.action == KeyActionType::PassThrough) return S_FALSE;
    ApplyEngineResult(context.Get(), result);
    return S_OK;
}

HRESULT QiQiTextService::HandleIntegratedCandidateKeyDown(
    WPARAM wparam, LPARAM lparam, BOOL* eaten) {
    if (!eaten) return E_INVALIDARG;
    *eaten = FALSE;
    const ComPtr<ITfContext> context = composition_lifecycle_.Context();
    if (!context) return S_FALSE;
    return OnKeyDown(context.Get(), wparam, lparam, eaten);
}

// ITfDisplayAttributeProvider
STDMETHODIMP QiQiTextService::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** ppEnum) noexcept {
    return CreateComObjectToOut<QiQiEnumDisplayAttributeInfo>(
        ppEnum, 0u, config_.underline_style, config_.bold_underline);
}

STDMETHODIMP QiQiTextService::GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo** ppInfo) noexcept {
    if (!ppInfo) {
        return E_INVALIDARG;
    }
    if (!IsEqualGUID(guid, kGuidDisplayAttributeInput)) {
        *ppInfo = nullptr;
        return E_INVALIDARG;
    }
    return CreateComObjectToOut<QiQiDisplayAttributeInfo>(
        ppInfo, config_.underline_style, config_.bold_underline);
}

} // namespace qiqi
