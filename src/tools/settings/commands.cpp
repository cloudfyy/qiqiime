// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/settings/internal.h"
#include "common/config/configclient.h"
#include "tools/settings/transfer.h"
#include "common/ui/dlgutil.h"
#include "common/ui/dictui.h"
#include "common/platform/fileutil.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/support/threadpool.h"
#include "common/log/logger.h"
#include "common/ui/theme.h"
#include "ime/engine/conversion.h"
#include "ime/engine/charset.h"
#include "ime/engine/dict.h"
#include "ime/engine/dictruntime.h"
#include "ime/engine/dictpublish.h"
#include "ime/engine/fullcode.h"
#include "ime/engine/pinyin.h"

#include <commctrl.h>
#include <windowsx.h>
#include <shellapi.h>
#include <algorithm>
#include <gsl/gsl>
#include <memory>
#include <new>
#include <utility>

namespace qiqi {

using namespace settings_detail;

namespace {
std::optional<HRESULT> save_notification_result_override_for_test;
std::optional<HRESULT> primary_dictionary_publish_result_override_for_test;
} // namespace

namespace settings_detail {

void SetSettingsSaveNotificationResultOverrideForTest(
    std::optional<HRESULT> result) noexcept {
    save_notification_result_override_for_test = result;
}

void SetSettingsPrimaryDictionaryPublishResultOverrideForTest(
    std::optional<HRESULT> result) noexcept {
    primary_dictionary_publish_result_override_for_test = result;
}

} // namespace settings_detail

DWORD settings_detail::OpenDictionaryManager(
    HWND owner, const std::filesystem::path& executable, UiLanguage language,
    gsl::not_null<decltype(&::ShellExecuteExW)> execute) {
#pragma warning(suppress : 26476) // Win32 requires this union-backed descriptor.
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = owner;
    info.lpVerb = L"open";
    info.lpFile = executable.c_str();
    info.nShow = SW_SHOWNORMAL;
    const BOOL launched = execute(&info);
    const DWORD error = launched ? ERROR_SUCCESS : ::GetLastError();
    const ScopedKernelHandle process(info.hProcess);
    if (!launched) {
        QIQI_LOG_CAT_WARN(log::Keyword::UI,
            "Settings failed to launch QiQiIMEDictManager.exe (error={})", error);
        ShowSettingsMessage(owner, language, SettingsMessageKind::DictManagerLaunchFailure);
    }
    return error;
}

namespace {

constexpr HRESULT kSettingsRevisionMismatch = HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);

void ShowSettingsSaveFailure(
    HWND hwnd, UiLanguage ui_language, HRESULT result) noexcept {
    ShowSettingsMessage(
        hwnd, ui_language, SettingsMessageKind::SaveFailure, result);
}

void RetrySettingsBeforeSave(
    HWND hwnd,
    DialogContext& ctx,
    UiLanguage language) noexcept {
    const auto* const original = &ctx;
    RequestSettingsConfigRefresh(hwnd, ctx);
    if (reinterpret_cast<const DialogContext*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA)) == original && !ctx.done) {
        ShowSettingsMessage(hwnd, language, SettingsMessageKind::DraftUnavailable);
    }
}

void ResumePendingSettingsRefresh(
    HWND hwnd,
    DialogContext& context) noexcept {
    if (!context.config_refresh_pending) {
        return;
    }
    try {
        RequestSettingsConfigRefresh(
            hwnd,
            context);
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "Settings pending refresh ran out of "
            "memory");
    } catch (
        const std::filesystem::
            filesystem_error& error) {
        QIQI_LOG_ERROR(
            "Settings pending refresh failed "
            "(error={})",
            error.code().value());
    } catch (const std::exception&) {
        QIQI_LOG_ERROR(
            "Settings pending refresh failed "
            "unexpectedly (hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                E_UNEXPECTED));
    } catch (...) {
        QIQI_LOG_ERROR(
            "Settings pending refresh failed "
            "unexpectedly");
    }
}

void CheckPrimaryDictRadio(HWND hwnd, PrimaryDict dict) noexcept {
    int target_id = kIdRadioJidian;
    if (dict == PrimaryDict::Haifeng) {
        target_id = kIdRadioHaifeng;
    } else if (dict == PrimaryDict::BuiltinOnly) {
        target_id = kIdRadioBuiltin;
    } else if (dict == PrimaryDict::Custom) {
        target_id = kIdRadioCustom;
    }
    for (const int id : {kIdRadioJidian, kIdRadioHaifeng, kIdRadioBuiltin, kIdRadioCustom}) {
        ::CheckDlgButton(hwnd, id, id == target_id ? BST_CHECKED : BST_UNCHECKED);
    }
}

} // namespace

std::filesystem::path settings_detail::GetSettingsModuleDirectory(
    const DialogContext& ctx) {
    const std::filesystem::path mod_path =
        GetModuleFilePath(ctx.instance ? ctx.instance : g_dll_instance);
    return mod_path.empty() ? std::filesystem::path{} : mod_path.parent_path();
}

namespace {

HRESULT PublishReplacementPrimaryDictionary(
    const std::filesystem::path& module_directory,
    const QiQiConfig& edited,
    bool registry_route,
    std::optional<HRESULT> result_override) {
    if (result_override) {
        return *result_override;
    }
    if (registry_route) return S_OK;
    DictionaryRuntime publisher;
    dictionary_publish::ConfigureDataBroker(publisher,
        ShouldUseDataBrokerForAuthoritativeWrites());
    publisher.SetPrimaryDirectoryPublisher(dictionary_publish::PrimarySyncDirectory);
    if (edited.primary_dict == PrimaryDict::Custom) {
        const auto load = publisher.LoadConfiguredPrimaryDictionaries(
            edited, module_directory, false);
        if (FAILED(load.hr) || load.used_fallback) {
            return FAILED(load.hr)
                ? load.hr
                : HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
    }
    return publisher.PublishPrimaryDictionarySnapshotResult();
}

HRESULT PublishReplacementPrimaryDictionaryNoThrow(
    const std::filesystem::path& module_directory,
    const QiQiConfig& edited,
    bool registry_route,
    std::optional<HRESULT> result_override) noexcept {
    try {
        return PublishReplacementPrimaryDictionary(
            module_directory,
            edited,
            registry_route,
            result_override);
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "Settings primary dictionary publication "
            "ran out of memory");
        return E_OUTOFMEMORY;
    } catch (const std::filesystem::filesystem_error& error) {
        QIQI_LOG_ERROR(
            "Settings primary dictionary publication "
            "failed (error={})",
            error.code().value());
        return E_UNEXPECTED;
    } catch (...) {
        QIQI_LOG_ERROR(
            "Settings primary dictionary publication "
            "failed unexpectedly");
        return E_UNEXPECTED;
    }
}

} // namespace

namespace settings_detail {

SettingsSaveValidationCompletion ValidateSettingsSaveWork(
    SettingsSaveWork work) noexcept {
    SettingsSaveValidationCompletion completion{
        .work = std::move(work)};
    try {
        const auto& edited = completion.work.request.value;
        if (edited.primary_dict == PrimaryDict::Custom) {
            const auto resolved = ResolveConfiguredDictionaryPath(
                completion.work.module_directory,
                edited.primary_dict_path);
            completion.primary_validation =
                WubiMappedDict::ValidateAndLoadPrimaryDictionary(
                    resolved);
            if (!completion.primary_validation) {
                completion.stage =
                    SettingsSaveValidationStage::PrimaryDictionary;
                completion.result =
                    HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
                return completion;
            }
        }
        if (edited.full_code_practice) {
            FullCodeIndex index;
            completion.result = index.OpenBundled();
            if (FAILED(completion.result)) {
                std::ignore =
                    log::CheckHResult(
                        completion.result,
                        "Settings::FullCodeIndex");
                completion.stage =
                    SettingsSaveValidationStage::FullCodeIndex;
                return completion;
            }
        }
        if (edited.enable_z_pinyin_lookup ||
            edited.show_pinyin_hint) {
            PinyinIndex index;
            completion.result =
                index.OpenBundled(
                    edited.show_pinyin_hint);
            if (FAILED(completion.result)) {
                std::ignore =
                    log::CheckHResult(
                        completion.result,
                        "Settings::PinyinIndex");
                completion.stage =
                    SettingsSaveValidationStage::PinyinIndex;
                return completion;
            }
        }
        if (edited.output_conversion !=
            completion.work.baseline_output_conversion) {
            ConversionIndex index;
            completion.result = index.OpenBundled();
            if (FAILED(completion.result)) {
                std::ignore =
                    log::CheckHResult(
                        completion.result,
                        "Settings::ConversionIndex");
                completion.stage =
                    SettingsSaveValidationStage::ConversionIndex;
                return completion;
            }
        }
        if (edited.character_set_filter !=
            CharacterSetFilter::AllUnicode) {
            CharacterSetIndex index;
            completion.result =
                index.OpenBundled();
            if (FAILED(completion.result)) {
                std::ignore =
                    log::CheckHResult(
                        completion.result,
                        "Settings::CharacterSetIndex");
                completion.stage =
                    SettingsSaveValidationStage::
                        CharacterSetIndex;
                return completion;
            }
        }
        if (edited.ime_skin_id != ImeSkinId::Default) {
            if (FAILED(completion.work.skin_catalog_result)) {
                completion.stage =
                    SettingsSaveValidationStage::Skin;
                completion.result =
                    completion.work.skin_catalog_result;
                return completion;
            }
            const HRESULT valid =
                ValidateImeSkinCatalog(
                    completion.work.skin_catalog);
            if (FAILED(valid) ||
                !FindImeSkin(
                    completion.work.skin_catalog,
                    edited.ime_skin_id)) {
                completion.stage =
                    SettingsSaveValidationStage::Skin;
                completion.result =
                    FAILED(valid)
                        ? valid
                        : HRESULT_FROM_WIN32(
                              ERROR_INVALID_DATA);
                return completion;
            }
        }
        return completion;
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "Settings background validation ran out of memory");
        completion.result = E_OUTOFMEMORY;
        completion.stage =
            SettingsSaveValidationStage::Complete;
        return completion;
    } catch (const std::filesystem::filesystem_error& error) {
        QIQI_LOG_ERROR(
            "Settings background validation failed (error={})",
            error.code().value());
        completion.result = E_UNEXPECTED;
        completion.stage =
            SettingsSaveValidationStage::Complete;
        return completion;
    } catch (...) {
        QIQI_LOG_ERROR(
            "Settings background validation failed unexpectedly");
        completion.result = E_UNEXPECTED;
        completion.stage =
            SettingsSaveValidationStage::Complete;
        return completion;
    }
}

} // namespace settings_detail

namespace {

struct SettingsSavePersistenceInput {
    ToolOperationIdentity identity;
    QiQiConfig edited;
    QiQiConfig baseline;
    std::filesystem::path module_directory;
    std::optional<std::wstring> registry_subkey;
    std::optional<HRESULT> notification_override;
    std::optional<HRESULT> primary_publish_override;
    uint64_t expected_revision = 0;
};

struct SettingsPrimarySelectionInput {
    ToolOperationIdentity identity;
    std::filesystem::path selected_path;
    std::filesystem::path module_directory;
    UiLanguage language = UiLanguage::Auto;
    PrimaryDict previous_primary =
        PrimaryDict::Jidian;
};

SettingsSaveCompletion MakeSettingsSaveCompletion(
    const SettingsSavePersistenceInput& input) {
    return {
        .identity = input.identity,
        .edited = input.edited,
        .baseline = input.baseline};
}

HRESULT PublishSettingsSaveCompletion(
    SettingsAsyncMailbox& mailbox,
    SettingsSaveCompletion completion) noexcept {
    const ToolOperationIdentity identity =
        completion.identity;
    const HRESULT posted =
        mailbox.Post(std::move(completion));
    if (FAILED(posted)) {
        QIQI_LOG_ERROR(
            "Settings save result could not be delivered "
            "(operation={}, generation={}, hr=0x{:08X})",
            identity.operation_id,
            identity.window_generation,
            gsl::narrow_cast<unsigned long>(
                posted));
    }
    return posted;
}

HRESULT SubmitSettingsSavePersistence(
    const DialogContext& context,
    SettingsSaveWork work) {
    const auto input =
        std::make_shared<const SettingsSavePersistenceInput>(
            SettingsSavePersistenceInput{
                .identity = work.identity,
                .edited = work.request.value,
                .baseline = std::move(work.baseline),
                .module_directory =
                    std::move(work.module_directory),
                .registry_subkey =
                    std::move(work.registry_subkey),
                .notification_override =
                    work.notification_override,
                .primary_publish_override =
                    work.primary_publish_override,
                .expected_revision =
                    work.request.expected_revision});
    const auto mailbox = context.async_mailbox;
    if (input->registry_subkey) {
        return SubmitModuleCallback(
            [mailbox,
             input]() noexcept {
                const ScopedComInitialization com(
                    COINIT_MULTITHREADED,
                    ComChangedApartmentMode::ReuseExisting);
                SettingsSaveCompletion completion{
                    .identity = input->identity};
                try {
                    completion.edited = input->edited;
                    completion.baseline =
                        input->baseline;
                    const uint64_t current_revision =
                        QueryRegistryConfigSequence(
                            input->registry_subkey->c_str());
                    if (current_revision == 0) {
                        completion.save_result = E_UNEXPECTED;
                    } else if (
                        current_revision !=
                        input->expected_revision) {
                        completion.save_result =
                            kSettingsRevisionMismatch;
                    } else {
                        completion.save_result =
                            SaveConfigToRegistryResult(
                                input->edited,
                                input->registry_subkey
                                    ->c_str());
                    }
                    if (SUCCEEDED(
                            completion.save_result)) {
                        completion.published_revision =
                            QueryRegistryConfigSequence(
                                input->registry_subkey
                                    ->c_str());
                        completion.notification_result =
                            input->notification_override
                                ? *input
                                      ->notification_override
                                : (SUCCEEDED(com.Result())
                                       ? BroadcastStandaloneGlobalCompartmentIncrementResult(
                                             kGuidCompartmentConfigVersion)
                                       : com.Result());
                        completion.primary_publish_result =
                            PublishReplacementPrimaryDictionaryNoThrow(
                                input->module_directory,
                                input->edited,
                                true,
                                input->primary_publish_override);
                    }
                } catch (const std::bad_alloc&) {
                    completion.save_result = E_OUTOFMEMORY;
                }
                std::ignore =
                    PublishSettingsSaveCompletion(
                        *mailbox,
                        std::move(completion));
            });
    }

    return config::SaveSnapshotAsync(
        {
            .expected_revision =
                input->expected_revision,
            .value = input->edited,
        },
        [mailbox, input](
            HRESULT result,
            const config::Snapshot& snapshot)
            noexcept {
            try {
                SettingsSaveCompletion completion =
                    MakeSettingsSaveCompletion(*input);
                completion.save_result = result;
                completion.published_revision =
                    snapshot.revision;
                completion.notification_result =
                    snapshot.notification_result;
                if (SUCCEEDED(result)) {
                    completion.primary_publish_result =
                        PublishReplacementPrimaryDictionaryNoThrow(
                            input->module_directory,
                            input->edited,
                            false,
                            input->primary_publish_override);
                }
                std::ignore =
                    PublishSettingsSaveCompletion(
                        *mailbox,
                        std::move(completion));
            } catch (const std::bad_alloc&) {
                SettingsSaveCompletion fallback;
                fallback.identity = input->identity;
                fallback.save_result =
                    result != S_OK
                        ? result
                        : E_OUTOFMEMORY;
                std::ignore =
                    PublishSettingsSaveCompletion(
                        *mailbox,
                        std::move(fallback));
            } catch (...) {
                QIQI_LOG_ERROR(
                    "Settings save completion failed "
                    "unexpectedly");
                SettingsSaveCompletion fallback;
                fallback.identity = input->identity;
                fallback.save_result = result;
                fallback.notification_result =
                    snapshot.notification_result;
                fallback.primary_publish_result =
                    E_UNEXPECTED;
                fallback.published_revision =
                    snapshot.revision;
                std::ignore =
                    PublishSettingsSaveCompletion(
                        *mailbox,
                        std::move(fallback));
            }
        });
}

} // namespace

void settings_detail::HandleSettingsSaveValidationCompletion(
    HWND hwnd,
    DialogContext& context,
    SettingsSaveValidationCompletion completion) {
    const ToolOperationIdentity identity =
        completion.work.identity;
    if (!IsCurrentSettingsAsyncOperation(
            context, identity) ||
        context.active_operation_kind !=
            SettingsAsyncOperationKind::Save) {
        return;
    }
    const auto* const original = &context;
    const UiLanguage language =
        completion.work.request.value.ui_language;
    const auto fail =
        [&](SettingsMessageKind kind,
            std::string_view stage,
            HRESULT result) {
        std::ignore =
            FinishSettingsAsyncOperation(
                context,
                identity,
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Failed,
                    .stage = stage,
                    .result = result,
                    .retryable = true});
        ResumePendingSettingsRefresh(
            hwnd,
            context);
        ShowSettingsMessage(
            hwnd,
            language,
            kind);
    };

    if (completion.stage ==
        SettingsSaveValidationStage::PrimaryDictionary) {
        fail(
            SettingsMessageKind::InvalidPrimaryDict,
            "validation",
            completion.result);
        return;
    }
    if (FAILED(completion.result)) {
        switch (completion.stage) {
            case SettingsSaveValidationStage::
                FullCodeIndex:
                fail(
                    SettingsMessageKind::
                        FullCodeUnavailable,
                    "validation",
                    completion.result);
                return;
            case SettingsSaveValidationStage::
                PinyinIndex:
                fail(
                    SettingsMessageKind::
                        PinyinUnavailable,
                    "validation",
                    completion.result);
                return;
            case SettingsSaveValidationStage::
                ConversionIndex:
                fail(
                    SettingsMessageKind::
                        ConversionUnavailable,
                    "validation",
                    completion.result);
                return;
            case SettingsSaveValidationStage::
                CharacterSetIndex:
                fail(
                    SettingsMessageKind::
                        CharacterSetUnavailable,
                    "validation",
                    completion.result);
                return;
            case SettingsSaveValidationStage::Skin:
                std::ignore =
                    FinishSettingsAsyncOperation(
                        context,
                        identity,
                        ToolOperationOutcome{
                            .status =
                                ToolOperationStatus::
                                    Failed,
                            .stage =
                                "validation",
                            .result =
                                completion
                                    .result,
                            .retryable = true});
                ResumePendingSettingsRefresh(
                    hwnd,
                    context);
                ReportSkinConfigurationFailure(
                    hwnd,
                    language,
                    completion.result);
                return;
            case SettingsSaveValidationStage::
                PrimaryDictionary:
                break;
            case SettingsSaveValidationStage::Complete:
                std::ignore =
                    FinishSettingsAsyncOperation(
                        context,
                        identity,
                        ToolOperationOutcome{
                            .status =
                                ToolOperationStatus::
                                    Failed,
                            .stage =
                                "validation",
                            .result =
                                completion
                                    .result,
                            .retryable = true});
                ResumePendingSettingsRefresh(
                    hwnd,
                    context);
                ShowSettingsSaveFailure(
                    hwnd,
                    language,
                    completion.result);
                return;
        }
    }
    bool confirm_primary = true;
    if (completion.primary_validation &&
        completion.primary_validation.diagnostics
                .invalid_lines != 0) {
        confirm_primary =
            dictionary_ui::ConfirmPartialDictionary(
            hwnd,
            language,
            true,
            completion.primary_validation.diagnostics);
    }
    if (reinterpret_cast<const DialogContext*>(
            ::GetWindowLongPtrW(
                hwnd,
                GWLP_USERDATA)) != original) {
        return;
    }
    if (!confirm_primary) {
        std::ignore =
            FinishSettingsAsyncOperation(
                context,
                identity,
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Idle});
        ResumePendingSettingsRefresh(
            hwnd,
            context);
        return;
    }
    if (reinterpret_cast<const DialogContext*>(
            ::GetWindowLongPtrW(
                hwnd,
                GWLP_USERDATA)) != original ||
        context.done) {
        return;
    }

    if (!completion.work.save_on_accept) {
        context.baseline_config =
            std::move(completion.work.baseline);
        if (context.config) {
            *context.config =
                std::move(
                    completion.work.request.value);
        }
        std::ignore =
            FinishSettingsAsyncOperation(
                context,
                identity,
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Succeeded,
                    .impact = {
                        .succeeded = 1}});
        ResumePendingSettingsRefresh(
            hwnd,
            context);
        context.accepted = true;
        context.done = true;
        ::PostMessageW(hwnd, WM_NULL, 0, 0);
        return;
    }

    HRESULT submitted = E_UNEXPECTED;
    try {
        std::ignore =
            context.operation_state
                .UpdateRunning(
                    identity,
                    "persistence");
        submitted =
            SubmitSettingsSavePersistence(
                context,
                std::move(completion.work));
    } catch (const std::bad_alloc&) {
        submitted = E_OUTOFMEMORY;
    } catch (const std::exception& error) {
        QIQI_LOG_ERROR(
            "Settings persistence setup failed: {}",
            error.what());
        submitted = E_UNEXPECTED;
    }
    if (FAILED(submitted)) {
        QIQI_LOG_ERROR(
            "Settings save could not be queued "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                submitted));
        std::ignore =
            FinishSettingsAsyncOperation(
                context,
                identity,
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Failed,
                    .stage =
                        "persistence",
                    .result = submitted,
                    .retryable = true});
        ResumePendingSettingsRefresh(
            hwnd,
            context);
        ShowSettingsSaveFailure(
            hwnd,
            language,
            submitted);
    }
}

void settings_detail::HandleSettingsSaveCompletion(
    HWND hwnd,
    DialogContext& context,
    SettingsSaveCompletion completion) {
    if (!IsCurrentSettingsAsyncOperation(
            context,
            completion.identity) ||
        context.active_operation_kind !=
            SettingsAsyncOperationKind::Save) {
        return;
    }
    const auto language =
        completion.edited.ui_language;
    const auto* const original = &context;
    if (SUCCEEDED(completion.save_result) &&
        completion.published_revision == 0) {
        completion.save_result = E_UNEXPECTED;
    }
    if (FAILED(completion.save_result)) {
        const HRESULT result =
            completion.save_result;
        std::ignore =
            FinishSettingsAsyncOperation(
                context,
                completion.identity,
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Failed,
                    .stage =
                        "persistence",
                    .result = result,
                    .retryable = true});
        if (result != kSettingsRevisionMismatch) {
            ResumePendingSettingsRefresh(
                hwnd,
                context);
        }
        QIQI_LOG_ERROR(
            "Settings save failed; retaining edits "
            "for retry (hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(result));
        if (result == kSettingsRevisionMismatch) {
            RequestSettingsConfigRefresh(
                hwnd,
                context);
            if (reinterpret_cast<const DialogContext*>(
                    ::GetWindowLongPtrW(
                        hwnd,
                        GWLP_USERDATA)) == original &&
                !context.done) {
                ShowSettingsMessage(
                    hwnd,
                    language,
                    SettingsMessageKind::SaveConflict,
                    result);
            }
        } else {
            ShowSettingsSaveFailure(
                hwnd,
                language,
                result);
        }
        return;
    }

    context.baseline_config =
        std::move(completion.baseline);
    context.baseline_revision =
        completion.published_revision;
    if (context.config) {
        *context.config =
            std::move(completion.edited);
    }
    UpdateSettingsWindowTitle(hwnd, context);
    const bool notification_failed =
        FAILED(
            completion
                .notification_result);
    const bool primary_publish_failed =
        FAILED(
            completion
                .primary_publish_result);
    ToolOperationOutcome outcome{
        .status =
            notification_failed ||
                    primary_publish_failed
                ? ToolOperationStatus::Partial
                : ToolOperationStatus::
                      Succeeded,
        .result =
            notification_failed
                ? completion
                      .notification_result
                : completion
                      .primary_publish_result,
        .impact = {
            .succeeded = 1,
            .failed =
                static_cast<size_t>(
                    notification_failed) +
                static_cast<size_t>(
                    primary_publish_failed),
            .effects_possible =
                notification_failed ||
                primary_publish_failed},
        .completed_stages =
            {"persistence"},
        .retryable =
            notification_failed ||
            primary_publish_failed};
    size_t completed_index = 1;
    size_t failed_index = 0;
    if (!notification_failed) {
        gsl::at(
            outcome.completed_stages,
            completed_index++) =
            "notification";
    }
    if (!primary_publish_failed) {
        gsl::at(
            outcome.completed_stages,
            completed_index) =
            "primary-publish";
    }
    if (notification_failed) {
        gsl::at(
            outcome.failed_stages,
            failed_index++) =
            "notification";
    }
    if (primary_publish_failed) {
        gsl::at(
            outcome.failed_stages,
            failed_index) =
            "primary-publish";
    }
    std::ignore =
        FinishSettingsAsyncOperation(
            context,
            completion.identity,
            outcome);
    ResumePendingSettingsRefresh(
        hwnd,
        context);

    if (notification_failed ||
        primary_publish_failed) {
        if (notification_failed) {
            ReportSettingsNotificationFailure(
                hwnd,
                language,
                completion.notification_result);
        }
        if (primary_publish_failed &&
            reinterpret_cast<const DialogContext*>(
                ::GetWindowLongPtrW(
                    hwnd,
                    GWLP_USERDATA)) == original &&
            !context.done) {
            ShowSettingsMessage(
                hwnd,
                language,
                SettingsMessageKind::
                    PrimaryDictionaryPublishFailure,
                completion.primary_publish_result);
        }
        return;
    }
    context.accepted = true;
    context.done = true;
    ::PostMessageW(hwnd, WM_NULL, 0, 0);
}

bool SelectCustomPrimaryDictionaryInSettings(
    HWND hwnd, const std::filesystem::path& file_path) noexcept {
    if (!hwnd || !::IsWindow(hwnd)) {
        return false;
    }
    auto* ctx = reinterpret_cast<DialogContext*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!ctx) {
        return false;
    }
    if (ctx->done ||
        IsSettingsOperationInProgress(*ctx) ||
        ctx->applying_draft) {
        return false;
    }
    const UiLanguage lang = GetSelectedUiLanguageFromCombo(hwnd, *ctx);
    ToolOperationIdentity identity;
    try {
        identity =
            BeginSettingsAsyncOperation(
                *ctx,
                SettingsAsyncOperationKind::
                    PrimaryDictionarySelection);
        if (identity.operation_id == 0) {
            return false;
        }
        const auto mailbox = ctx->async_mailbox;
        const auto input =
            std::make_shared<
                const SettingsPrimarySelectionInput>(
                SettingsPrimarySelectionInput{
                    .identity = identity,
                    .selected_path = file_path,
                    .module_directory =
                        GetSettingsModuleDirectory(
                            *ctx),
                    .language = lang,
                    .previous_primary =
                        ctx->last_valid_primary_dict});
        const HRESULT submitted =
            SubmitModuleCallback(
                [mailbox,
                 input]()
                    noexcept {
                    SettingsPrimaryDictionarySelectionCompletion
                        completion{
                            .identity =
                                input->identity,
                            .language =
                                input->language,
                            .previous_primary =
                                input->previous_primary};
                    try {
                        completion.selected_path =
                            input->selected_path;
                        const auto resolved =
                            ResolveConfiguredDictionaryPath(
                                input->module_directory,
                                input->selected_path
                                    .wstring());
                        completion.validation =
                            WubiMappedDict::
                                ValidateAndLoadPrimaryDictionary(
                                    resolved);
                        completion.result =
                            completion.validation
                                ? S_OK
                                : HRESULT_FROM_WIN32(
                                      ERROR_INVALID_DATA);
                    } catch (const std::bad_alloc&) {
                        completion.result =
                            E_OUTOFMEMORY;
                    } catch (...) {
                        QIQI_LOG_ERROR(
                            "Settings custom dictionary "
                            "validation failed unexpectedly");
                        completion.result =
                            E_UNEXPECTED;
                    }
                    std::ignore =
                        mailbox->Post(
                            std::move(completion));
                });
        if (FAILED(submitted)) {
            std::ignore =
                FinishSettingsAsyncOperation(
                    *ctx,
                    identity,
                    ToolOperationOutcome{
                        .status =
                            ToolOperationStatus::
                                Failed,
                        .stage =
                            "capture",
                        .result = submitted,
                        .retryable = true});
            ResumePendingSettingsRefresh(
                hwnd,
                *ctx);
            ShowSettingsSaveFailure(
                hwnd,
                lang,
                submitted);
            return false;
        }
        return true;
    } catch (const std::bad_alloc&) {
        std::ignore =
            FinishSettingsAsyncOperation(
                *ctx,
                identity,
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Failed,
                    .stage =
                        "validation",
                    .result = E_OUTOFMEMORY,
                    .retryable = true});
        ResumePendingSettingsRefresh(
            hwnd,
            *ctx);
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Dictionary,
            "Settings custom dictionary validation "
            "allocation failed");
        ShowSettingsSaveFailure(
            hwnd,
            lang,
            E_OUTOFMEMORY);
        return false;
    } catch (const std::filesystem::filesystem_error& error) {
        std::ignore =
            FinishSettingsAsyncOperation(
                *ctx,
                identity,
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Failed,
                    .stage =
                        "validation",
                    .result = E_UNEXPECTED,
                    .retryable = true});
        ResumePendingSettingsRefresh(
            hwnd,
            *ctx);
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Dictionary,
            "Settings custom dictionary validation "
            "failed (error={})",
            error.code().value());
        ShowSettingsSaveFailure(
            hwnd,
            lang,
            E_UNEXPECTED);
        return false;
    }
}

void settings_detail::
    HandleSettingsPrimaryDictionarySelectionCompletion(
        HWND hwnd,
        DialogContext& context,
        SettingsPrimaryDictionarySelectionCompletion
            completion) {
    if (!IsCurrentSettingsAsyncOperation(
            context,
            completion.identity) ||
        context.active_operation_kind !=
            SettingsAsyncOperationKind::
                PrimaryDictionarySelection) {
        return;
    }
    const auto* const original = &context;
    const auto restore_selection =
        [&]() noexcept {
            CheckPrimaryDictRadio(
                hwnd,
                completion.previous_primary);
            UpdateDependentSettingsControls(hwnd);
            ::InvalidateRect(
                hwnd,
                nullptr,
                FALSE);
        };
    if (FAILED(completion.result) ||
        !completion.validation) {
        std::ignore =
            FinishSettingsAsyncOperation(
                context,
                completion.identity,
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Failed,
                    .stage =
                        "validation",
                    .result =
                        completion.result,
                    .retryable =
                        completion.result ==
                            E_OUTOFMEMORY ||
                        completion.result ==
                            E_UNEXPECTED});
        restore_selection();
        if (completion.validation.status !=
            PrimaryDictValidationStatus::EmptyPath) {
            QIQI_LOG_CAT_WARN(
                log::Keyword::Dictionary,
                "Settings rejected invalid custom "
                "primary dictionary '{}' (status={}, "
                "error={})",
                WideToUtf8(
                    completion.selected_path
                        .wstring()),
                static_cast<unsigned int>(
                    completion.validation.status),
                completion.validation.win32_error);
        }
        ResumePendingSettingsRefresh(
            hwnd,
            context);
        if (completion.result == E_OUTOFMEMORY ||
            completion.result == E_UNEXPECTED) {
            ShowSettingsSaveFailure(
                hwnd,
                completion.language,
                completion.result);
        } else {
            ShowSettingsMessage(
                hwnd,
                completion.language,
                SettingsMessageKind::
                    InvalidPrimaryDict);
        }
        return;
    }

    const bool accepted =
        dictionary_ui::ConfirmPartialDictionary(
            hwnd,
            completion.language,
            true,
            completion.validation.diagnostics);
    if (reinterpret_cast<const DialogContext*>(
            ::GetWindowLongPtrW(
                hwnd,
                GWLP_USERDATA)) != original ||
        context.done) {
        return;
    }
    std::ignore =
        FinishSettingsAsyncOperation(
            context,
            completion.identity,
            ToolOperationOutcome{
                .status =
                    accepted
                        ? ToolOperationStatus::
                              Succeeded
                        : ToolOperationStatus::
                              Idle,
                .impact = {
                    .succeeded =
                        accepted
                            ? size_t{1}
                            : size_t{0}}});
    if (!accepted) {
        restore_selection();
        ResumePendingSettingsRefresh(
            hwnd,
            context);
        return;
    }

    context.custom_primary_dict_path =
        completion.selected_path.wstring();
    context.last_valid_primary_dict =
        PrimaryDict::Custom;
    CheckPrimaryDictRadio(
        hwnd,
        PrimaryDict::Custom);
    const auto& str =
        GetUiStrings(completion.language);
    ::SetDlgItemTextW(
        hwnd,
        kIdLblCustomPrimaryPath,
        ResolveDictionaryPathDisplayText(
            context.custom_primary_dict_path,
            str.dlg_lbl_custom_dict_none));
    UpdateDependentSettingsControls(hwnd);
    UpdateSettingsWindowTitle(
        hwnd,
        context);
    ::InvalidateRect(
        hwnd,
        nullptr,
        FALSE);
    ResumePendingSettingsRefresh(
        hwnd,
        context);
}
namespace {

bool BrowseCustomPrimaryDictionary(HWND hwnd, const DialogContext& ctx) noexcept {
    try {
        const UiLanguage lang = GetSelectedUiLanguageFromCombo(hwnd, ctx);
        std::filesystem::path selected_path;
        if (!dialog_detail::PromptForPrimaryDictionaryFile(
                hwnd, lang, ctx.custom_primary_dict_path, selected_path)) {
            return false;
        }
        return SelectCustomPrimaryDictionaryInSettings(hwnd, selected_path);
    } catch (...) {
        QIQI_LOG_CAT_ERROR(log::Keyword::UI, "BrowseCustomPrimaryDictionary failed with an exception");
        return false;
    }
}

} // namespace

void HandleSettingsCommand(HWND hwnd, WPARAM wparam, DialogContext& ctx) {
    if (ctx.done ||
        IsSettingsOperationInProgress(ctx) ||
        ctx.applying_draft) return;
    const UINT id = LOWORD(wparam);
    if (ctx.draft_to_recover && id != kIdBtnCancel && id != kIdBtnDictManager &&
        id != kIdBtnExportConfig && id != kIdBtnOpenGitHub) {
        if (id == kIdBtnOk) {
            RetrySettingsBeforeSave(hwnd, ctx, ctx.draft_to_recover->ui_language);
        }
        return;
    }
    switch (id) {
        case kIdRadioJidian:
            CheckPrimaryDictRadio(hwnd, PrimaryDict::Jidian);
            ctx.last_valid_primary_dict = PrimaryDict::Jidian;
            UpdateDependentSettingsControls(hwnd);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return;
        case kIdRadioHaifeng:
            CheckPrimaryDictRadio(hwnd, PrimaryDict::Haifeng);
            ctx.last_valid_primary_dict = PrimaryDict::Haifeng;
            UpdateDependentSettingsControls(hwnd);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return;
        case kIdRadioBuiltin:
            CheckPrimaryDictRadio(hwnd, PrimaryDict::BuiltinOnly);
            ctx.last_valid_primary_dict = PrimaryDict::BuiltinOnly;
            UpdateDependentSettingsControls(hwnd);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return;
        case kIdRadioCustom:
            CheckPrimaryDictRadio(hwnd, PrimaryDict::Custom);
            ctx.last_valid_primary_dict = PrimaryDict::Custom;
            UpdateDependentSettingsControls(hwnd);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return;
        case kIdBtnBrowsePrimaryDict:
            if (::IsDlgButtonChecked(hwnd, kIdRadioCustom) != BST_CHECKED) {
                QIQI_LOG_DEBUG("Settings ignored Browse command without a selected custom dictionary");
                return;
            }
            std::ignore = BrowseCustomPrimaryDictionary(hwnd, ctx);
            return;
        case kIdComboUiLang:
            if (HIWORD(wparam) == CBN_SELCHANGE) {
                RefreshSettingsLanguage(hwnd, ctx);
            }
            return;
        case kIdChkEasyReading:
            if (HIWORD(wparam) == BN_CLICKED) {
                ApplySettingsDisplayPreview(hwnd, ctx);
            }
            return;
        case kIdComboUiTheme:
            if (HIWORD(wparam) == CBN_SELCHANGE) ApplySettingsDisplayPreview(hwnd, ctx);
            return;
        case kIdComboImeSkin:
            if (HIWORD(wparam) == CBN_DROPDOWN) {
                const HWND combo = ::GetDlgItem(hwnd, kIdComboImeSkin);
                const LRESULT count = ::SendMessageW(combo, CB_GETCOUNT, 0, 0);
                const LRESULT item_height = ::SendMessageW(combo, CB_GETITEMHEIGHT, 0, 0);
                if (count <= 0 || item_height <= 0) {
                    QIQI_LOG_WARN("Settings skin dropdown item metrics unavailable");
                    return;
                }
                RECT bounds{};
                if (!::GetWindowRect(combo, &bounds)) {
                    QIQI_LOG_WARN("Settings skin dropdown bounds query failed (error={})", ::GetLastError());
                    return;
                }
                const RECT work = QueryActiveMonitor(combo).work_area;
                const LONG above = std::clamp(bounds.top, work.top, work.bottom) - work.top;
                const LONG below = work.bottom - std::clamp(bounds.bottom, work.top, work.bottom);
                const LRESULT edge =
                    gsl::narrow_cast<LRESULT>(
                        ::GetSystemMetricsForDpi(
                            SM_CYEDGE, ctx.d2d.dpi));
                const LRESULT available =
                    std::max(
                        gsl::narrow_cast<LRESULT>(above),
                        gsl::narrow_cast<LRESULT>(below)) -
                    2 * edge;
                const LRESULT visible = std::clamp(available / item_height, LRESULT{1}, count);
                if (!::SendMessageW(combo, CB_SETMINVISIBLE, gsl::narrow_cast<WPARAM>(visible), 0)) {
                    QIQI_LOG_WARN("Settings skin dropdown visible row count update failed");
                }
            } else if (HIWORD(wparam) == CBN_SELCHANGE) {
                HandleSettingsSkinSelection(hwnd, ctx);
            }
            return;
        case kIdBtnCandidateFont:
            if (HIWORD(wparam) == BN_CLICKED) {
                std::ignore = ShowSettingsCandidateFontMenu(hwnd, ctx);
            }
            return;
        case kIdComboUiTextScale:
            if (HIWORD(wparam) == CBN_SELCHANGE) {
                if (::IsDlgButtonChecked(hwnd, kIdChkEasyReading) == BST_CHECKED &&
                    ::SendDlgItemMessageW(hwnd, kIdComboUiTextScale, CB_GETCURSEL, 0, 0) <
                        static_cast<LRESULT>(UiTextScale::Percent150)) {
                    ::SendDlgItemMessageW(hwnd, kIdComboUiTextScale, CB_SETCURSEL,
                        static_cast<WPARAM>(std::max(ctx.preview_scale, UiTextScale::Percent150)), 0);
                }
                ApplySettingsDisplayPreview(hwnd, ctx);
            }
            return;
        case kIdChkWubiDecomposition:
            if (HIWORD(wparam) == BN_CLICKED) {
                UpdateDependentSettingsControls(hwnd);
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            return;
        case kIdComboUnderlineStyle:
            if (HIWORD(wparam) == CBN_SELCHANGE) {
                UpdateDependentSettingsControls(hwnd);
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            return;
        case kIdChkBoldUnderline:
            if (const HWND combo = ::GetDlgItem(hwnd, kIdComboUnderlineStyle)) {
                ::InvalidateRect(combo, nullptr, FALSE);
            }
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return;
        case kIdBtnRestoreDefaults: {
            // Restored values are unsaved edits, not a new external-configuration baseline.
            std::ignore = log::CheckHResult(RenderSettingsDraft(hwnd, ctx, QiQiConfig{}),
                                           "Settings::RestoreDefaults");
            return;
        }
        case kIdBtnImportConfig:
        case kIdBtnExportConfig:
            PromptSettingsBackupTransfer(hwnd, LOWORD(wparam) == kIdBtnImportConfig);
            return;
        case kIdBtnOk: {
            if (!ctx.config) {
                ctx.accepted = true;
                ctx.done = true;
                ::PostMessageW(hwnd, WM_NULL, 0, 0);
                return;
            }
            SettingsSaveWork work;
            try {
                work.request.expected_revision =
                    ctx.baseline_revision;
                work.request.value = *ctx.config;
                const HRESULT read =
                    ReadSettingsDraft(
                        hwnd,
                        work.request.value);
                if (!log::CheckHResult(
                        read,
                        "Settings::ReadDraftForSave")) {
                    ctx.operation_state.Set(
                        ToolOperationOutcome{
                            .status =
                                ToolOperationStatus::
                                    Failed,
                            .operation =
                                "settings.save",
                            .stage =
                                "capture",
                            .result = read,
                            .retryable = true});
                    ShowSettingsSaveFailure(
                        hwnd,
                        GetSelectedUiLanguageFromCombo(
                            hwnd,
                            ctx),
                        read);
                    return;
                }
                work.baseline =
                    work.request.value;
                work.module_directory =
                    GetSettingsModuleDirectory(ctx);
                work.baseline_output_conversion =
                    ctx.baseline_config.output_conversion;
                work.skin_catalog =
                    ctx.skin_catalog;
                work.skin_catalog_result =
                    ctx.skin_catalog_result;
                work.save_on_accept =
                    ctx.save_on_accept;
                if (HasConfigRegistrySubKeyOverride()) {
                    work.registry_subkey =
                        GetActiveConfigRegistrySubKey();
                }
                work.notification_override =
                    save_notification_result_override_for_test;
                work.primary_publish_override =
                    primary_dictionary_publish_result_override_for_test;
            } catch (const std::bad_alloc&) {
                ctx.operation_state.Set(
                    ToolOperationOutcome{
                        .status =
                            ToolOperationStatus::
                                Failed,
                        .operation =
                            "settings.save",
                        .stage =
                            "capture",
                        .result =
                            E_OUTOFMEMORY,
                        .retryable = true});
                QIQI_LOG_ERROR(
                    "Settings save could not copy configuration");
                ShowSettingsSaveFailure(
                    hwnd,
                    GetSelectedUiLanguageFromCombo(
                        hwnd,
                        ctx),
                    E_OUTOFMEMORY);
                return;
            } catch (
                const std::filesystem::
                    filesystem_error& error) {
                ctx.operation_state.Set(
                    ToolOperationOutcome{
                        .status =
                            ToolOperationStatus::
                                Failed,
                        .operation =
                            "settings.save",
                        .stage =
                            "capture",
                        .result =
                            E_UNEXPECTED,
                        .retryable = true});
                QIQI_LOG_ERROR(
                    "Settings save setup failed "
                    "(error={})",
                    error.code().value());
                ShowSettingsSaveFailure(
                    hwnd,
                    GetSelectedUiLanguageFromCombo(
                        hwnd,
                        ctx),
                    E_UNEXPECTED);
                return;
            }
            if (ctx.draft_to_recover) {
                RetrySettingsBeforeSave(
                    hwnd,
                    ctx,
                    ctx.draft_to_recover
                        ->ui_language);
                return;
            }

            work.identity =
                BeginSettingsAsyncOperation(
                    ctx,
                    SettingsAsyncOperationKind::Save);
            if (work.identity.operation_id == 0) {
                return;
            }
            const ToolOperationIdentity identity =
                work.identity;
            const UiLanguage language =
                work.request.value.ui_language;
            const auto mailbox =
                ctx.async_mailbox;
            const HRESULT submitted =
                SubmitModuleCallback(
                    [mailbox,
                     work =
                         std::move(work)]()
                        mutable noexcept {
                        auto completion =
                            ValidateSettingsSaveWork(
                                std::move(work));
                        std::ignore =
                            mailbox->Post(
                                std::move(
                                    completion));
                    });
            if (FAILED(submitted)) {
                std::ignore =
                    FinishSettingsAsyncOperation(
                        ctx,
                        identity,
                        ToolOperationOutcome{
                            .status =
                                ToolOperationStatus::
                                    Failed,
                            .stage =
                                "capture",
                            .result =
                                submitted,
                            .retryable = true});
                ShowSettingsSaveFailure(
                    hwnd,
                    language,
                    submitted);
            }
            return;
        }
        case kIdBtnCancel:
            ctx.accepted = false;
            ctx.done = true;
            ::PostMessageW(hwnd, WM_NULL, 0, 0);
            return;
        case kIdBtnOpenGitHub: {
            const HINSTANCE result = ::ShellExecuteW(
                hwnd, L"open", kGitHubRepoUrl, nullptr, nullptr,
                SW_SHOWNORMAL);
            if (reinterpret_cast<INT_PTR>(result) <= 32) {
                QIQI_LOG_ERROR(
                    "Settings GitHub launch failed (error={})",
                    reinterpret_cast<INT_PTR>(result));
            }
            return;
        }
        case kIdBtnDictManager: {
            const std::filesystem::path mod_path = GetModuleFilePath(ctx.instance ? ctx.instance : g_dll_instance);
            const std::filesystem::path exe_path =
                mod_path.empty() ? std::filesystem::path(L"QiQiIMEDictManager.exe")
                                 : (mod_path.parent_path() / L"QiQiIMEDictManager.exe");
            std::ignore = OpenDictionaryManager(
                hwnd, exe_path, GetSelectedUiLanguageFromCombo(hwnd, ctx));
            return;
        }
        default:
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return;
    }
}

} // namespace qiqi
