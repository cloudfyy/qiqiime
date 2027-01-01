// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/settings/transfer.h"
#include "tools/settings/internal.h"

#include "common/ui/dlgutil.h"
#include "common/config/configclient.h"
#include "common/support/i18n.h"
#include "common/support/threadpool.h"
#include "ime/engine/backup.h"

#include <format>
#include <memory>
#include <new>

namespace qiqi::settings_detail {
namespace {

DialogContext* Context(HWND hwnd) noexcept {
    if (!::IsWindow(hwnd)) return nullptr;
    return reinterpret_cast<DialogContext*>(
        ::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

void ShowBackupExportResult(
    HWND hwnd,
    UiLanguage language,
    HRESULT result) {
    const bool success = SUCCEEDED(result);
    const std::wstring message = success
        ? std::wstring(LocalizedUiText(
            language,
            L"已导出完整 ZIP 备份。",
            L"Complete ZIP backup exported."))
        : std::format(
            L"{}\r\nHRESULT: 0x{:08X}",
            LocalizedUiText(
                language,
                L"创建完整 ZIP 备份失败。",
                L"Failed to create complete ZIP backup."),
            static_cast<unsigned long>(result));
    if (!::MessageBoxW(
            hwnd,
            message.c_str(),
            GetUiStrings(language).dlg_title,
            MB_OK |
                (success
                     ? MB_ICONINFORMATION
                     : MB_ICONERROR))) {
        QIQI_LOG_ERROR(
            "Backup export result dialog failed (error={})",
            ::GetLastError());
    }
}

void ShowBackupRestoreResult(
    HWND hwnd,
    UiLanguage language,
    const BackupRestoreResult& result) {
    const auto message =
        FormatBackupRestoreMessage(result, language);
    const UINT icon =
        result.status == BackupRestoreStatus::Success
            ? MB_ICONINFORMATION
            : MB_ICONWARNING;
    if (!::MessageBoxW(
            hwnd,
            message.c_str(),
            GetUiStrings(language).dlg_title,
            MB_OK | icon)) {
        QIQI_LOG_ERROR(
            "Backup restore result dialog failed (error={})",
            ::GetLastError());
    }
}

HRESULT RefreshSettingsAfterRestore(
    HWND hwnd,
    DialogContext& context,
    config::Snapshot snapshot) {
    if (snapshot.revision == 0) {
        QIQI_LOG_WARN(
            "Restored backup configuration could "
            "not be reloaded");
        return E_UNEXPECTED;
    }
    QiQiConfig restored =
        std::move(snapshot.value);
    try {
        QiQiConfig bound = restored;
        QiQiConfig baseline = restored;
        NormalizeSettingsBaseline(baseline);
        const HRESULT render =
            RenderSettingsDraft(
                hwnd,
                context,
                restored);
        if (FAILED(render)) {
            return render;
        }
        *context.config = std::move(bound);
        context.baseline_config =
            std::move(baseline);
        context.baseline_revision =
            snapshot.revision;
        UpdateSettingsWindowTitle(
            hwnd,
            context);
        return S_OK;
    } catch (const std::bad_alloc&) {
        QIQI_LOG_WARN(
            "Restored backup settings refresh ran "
            "out of memory");
        return E_OUTOFMEMORY;
    }
}

struct BackupTransferWorkerInput {
    ToolOperationIdentity identity;
    SettingsAsyncOperationKind kind =
        SettingsAsyncOperationKind::BackupExport;
    std::filesystem::path path;
    std::filesystem::path module_directory;
    std::optional<BackupConflictMode> mode;
    std::optional<std::wstring> registry_subkey;
};

HRESULT SubmitBackupTransfer(
    DialogContext& context,
    SettingsAsyncOperationKind kind,
    const std::filesystem::path& path,
    std::optional<BackupConflictMode> mode) {
    const ToolOperationIdentity identity =
        BeginSettingsAsyncOperation(
            context,
            kind);
    if (identity.operation_id == 0) {
        return E_ABORT;
    }
    const auto mailbox = context.async_mailbox;
    HRESULT submitted = E_UNEXPECTED;
    try {
        const auto input =
            std::make_shared<
                const BackupTransferWorkerInput>(
                BackupTransferWorkerInput{
                    .identity = identity,
                    .kind = kind,
                    .path = path,
                    .module_directory =
                        GetSettingsModuleDirectory(
                            context),
                    .mode = mode,
                    .registry_subkey =
                        HasConfigRegistrySubKeyOverride()
                            ? std::optional<
                                  std::wstring>(
                                  GetActiveConfigRegistrySubKey())
                            : std::optional<
                                  std::wstring>{}});
        submitted = SubmitModuleCallback(
            [mailbox,
             input]()
                noexcept {
                const ScopedComInitialization com(
                    COINIT_MULTITHREADED,
                    ComChangedApartmentMode::ReuseExisting);
                SettingsTransferCompletion completion{
                    .identity = input->identity,
                    .kind = input->kind};
                try {
                    if (FAILED(com.Result())) {
                        completion.result =
                            com.Result();
                        if (input->kind ==
                            SettingsAsyncOperationKind::
                                BackupRestore) {
                            completion.restore.status =
                                BackupRestoreStatus::
                                    Failed;
                            completion.restore.stage =
                                BackupRestoreStage::
                                    Prepare;
                            completion.restore.error =
                                com.Result();
                        }
                    } else {
                        CompleteBackup backup(
                            input->module_directory);
                        if (input->kind ==
                            SettingsAsyncOperationKind::
                                BackupExport) {
                            completion.result =
                                backup.CreateFileResult(
                                    input->path, LoadConfig());
                        } else if (
                            input->kind ==
                                SettingsAsyncOperationKind::
                                    BackupRestore &&
                            input->mode) {
                            completion.restore =
                                backup.RestoreFile(
                                    input->path,
                                    *input->mode);
                            completion.result =
                                completion.restore
                                            .status ==
                                        BackupRestoreStatus::
                                            Success
                                    ? S_OK
                                    : completion.restore
                                          .error;
                            completion
                                .restore_refresh_requested =
                                completion.restore.summary
                                        .config_restored ||
                                completion.restore.status ==
                                    BackupRestoreStatus::
                                        Success;
                            if (completion
                                    .restore_refresh_requested) {
                                completion.refresh_result =
                                    input->registry_subkey
                                        ? (LoadConfigFromRegistry(
                                               completion
                                                   .restored_snapshot
                                                   .value,
                                               &completion
                                                    .restored_snapshot
                                                    .revision,
                                               input
                                                   ->registry_subkey
                                                   ->c_str())
                                               ? S_OK
                                               : E_FAIL)
                                        : config::CopyCachedSnapshot(
                                              completion
                                                  .restored_snapshot);
                                if (completion.refresh_result ==
                                    S_FALSE) {
                                    completion.refresh_result =
                                        E_PENDING;
                                }
                            }
                        } else {
                            completion.result =
                                E_INVALIDARG;
                        }
                    }
                } catch (const std::bad_alloc&) {
                    completion.result =
                        E_OUTOFMEMORY;
                    if (input->kind ==
                        SettingsAsyncOperationKind::
                            BackupRestore) {
                        completion.restore.status =
                            BackupRestoreStatus::Failed;
                        completion.restore.stage =
                            BackupRestoreStage::Read;
                        completion.restore.error =
                            E_OUTOFMEMORY;
                    }
                } catch (
                    const std::filesystem::
                        filesystem_error& error) {
                    QIQI_LOG_ERROR(
                        "Settings backup transfer "
                        "failed (error={})",
                        error.code().value());
                    completion.result =
                        E_UNEXPECTED;
                    if (input->kind ==
                        SettingsAsyncOperationKind::
                            BackupRestore) {
                        completion.restore.status =
                            BackupRestoreStatus::Failed;
                        completion.restore.stage =
                            BackupRestoreStage::Read;
                        completion.restore.error =
                            E_UNEXPECTED;
                    }
                } catch (...) {
                    QIQI_LOG_ERROR(
                        "Settings backup transfer "
                        "failed unexpectedly");
                    completion.result =
                        E_UNEXPECTED;
                    if (input->kind ==
                        SettingsAsyncOperationKind::
                            BackupRestore) {
                        completion.restore.status =
                            BackupRestoreStatus::Failed;
                        completion.restore.stage =
                            BackupRestoreStage::Read;
                        completion.restore.error =
                            E_UNEXPECTED;
                    }
                }
                std::ignore =
                    mailbox->Post(
                        std::move(completion));
            });
    } catch (const std::bad_alloc&) {
        submitted = E_OUTOFMEMORY;
    } catch (
        const std::filesystem::filesystem_error& error) {
        QIQI_LOG_ERROR(
            "Settings backup transfer setup failed "
            "(error={})",
            error.code().value());
        submitted = E_UNEXPECTED;
    } catch (const std::exception& error) {
        QIQI_LOG_ERROR(
            "Settings backup transfer setup "
            "failed: {}",
            error.what());
        submitted = E_UNEXPECTED;
    }
    if (FAILED(submitted)) {
        QIQI_LOG_ERROR(
            "Settings backup transfer could not be "
            "queued (hr=0x{:08X})",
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
                        "transfer",
                    .result = submitted,
                    .retryable = true});
    }
    return submitted;
}

} // namespace

HRESULT ExportSettingsBackup(
    HWND hwnd,
    const std::filesystem::path& path) {
    auto* context = Context(hwnd);
    if (!context || !context->config ||
        context->done ||
        IsSettingsOperationInProgress(*context)) {
        QIQI_LOG_WARN(
            "Settings backup export requires an "
            "idle bound settings window");
        return E_ABORT;
    }
    const HRESULT submitted =
        SubmitBackupTransfer(
            *context,
            SettingsAsyncOperationKind::BackupExport,
            path,
            std::nullopt);
    if (FAILED(submitted)) {
        ShowBackupExportResult(
            hwnd,
            GetSelectedUiLanguageFromCombo(
                hwnd,
                *context),
            submitted);
    }
    return submitted;
}

HRESULT RestoreSettingsBackup(
    HWND hwnd,
    const std::filesystem::path& path,
    BackupRestoreModeChooser chooser) {
    auto* context = Context(hwnd);
    if (!context || !context->config ||
        context->done ||
        IsSettingsOperationInProgress(*context)) {
        QIQI_LOG_WARN(
            "Settings backup restore requires an "
            "idle bound settings window");
        return E_ABORT;
    }
    if (!chooser) {
        return E_INVALIDARG;
    }
    const UiLanguage language =
        GetSelectedUiLanguageFromCombo(
            hwnd,
            *context);
    const auto mode = chooser(hwnd, language);
    if (!mode) {
        return S_FALSE;
    }
    const HRESULT submitted =
        SubmitBackupTransfer(
            *context,
            SettingsAsyncOperationKind::BackupRestore,
            path,
            mode);
    if (FAILED(submitted)) {
        BackupRestoreResult failed;
        failed.status =
            BackupRestoreStatus::Failed;
        failed.stage =
            BackupRestoreStage::Prepare;
        failed.error = submitted;
        ShowBackupRestoreResult(
            hwnd,
            language,
            failed);
    }
    return submitted;
}

void HandleSettingsTransferCompletion(
    HWND hwnd,
    DialogContext& context,
    SettingsTransferCompletion completion) {
    if (!IsCurrentSettingsAsyncOperation(
            context,
            completion.identity) ||
        context.active_operation_kind !=
            completion.kind) {
        return;
    }
    const UiLanguage language =
        GetSelectedUiLanguageFromCombo(
            hwnd,
            context);
    if (completion.kind ==
        SettingsAsyncOperationKind::BackupExport) {
        const ToolOperationOutcome outcome{
            .status =
                SUCCEEDED(completion.result)
                    ? ToolOperationStatus::
                          Succeeded
                    : ToolOperationStatus::
                          Failed,
            .stage = "export",
            .result = completion.result,
            .impact = {
                .succeeded =
                    SUCCEEDED(
                        completion.result)
                        ? size_t{1}
                        : size_t{0},
                .failed =
                    FAILED(completion.result)
                        ? size_t{1}
                        : size_t{0}},
            .retryable =
                FAILED(completion.result)};
        std::ignore =
            FinishSettingsAsyncOperation(
                context,
                completion.identity,
                outcome);
        if (context.config_refresh_pending) {
            RequestSettingsConfigRefresh(
                hwnd,
                context);
        }
        if (FAILED(completion.result)) {
            ShowBackupExportResult(
                hwnd,
                language,
                completion.result);
        }
        return;
    }

    if (completion
            .restore_refresh_requested) {
        HRESULT refreshed =
            completion.refresh_result;
        if (SUCCEEDED(refreshed)) {
            refreshed =
                RefreshSettingsAfterRestore(
                    hwnd,
                    context,
                    std::move(
                        completion
                            .restored_snapshot));
        }
        if (FAILED(refreshed)) {
            completion.restore.status =
                BackupRestoreStatus::Partial;
            completion.restore.stage =
                BackupRestoreStage::Refresh;
            completion.restore.error =
                refreshed;
            completion.restore.refresh_error =
                refreshed;
            ++completion.restore
                  .operations_failed;
        }
    }
    const ToolOperationOutcome outcome =
        BackupRestoreOperationOutcome(
            "settings.backup-restore",
            completion.restore);
    std::ignore =
        FinishSettingsAsyncOperation(
            context,
            completion.identity,
            outcome);
    if (context.config_refresh_pending) {
        RequestSettingsConfigRefresh(
            hwnd,
            context);
    }
    if (completion.restore.status !=
        BackupRestoreStatus::Success) {
        ShowBackupRestoreResult(
            hwnd,
            language,
            completion.restore);
    }
}

void PromptSettingsBackupTransfer(
    HWND hwnd,
    bool importing,
    const dialog_detail::FileDialogApi& api) {
    auto* context = Context(hwnd);
    if (!context || !context->config ||
        context->done ||
        IsSettingsOperationInProgress(*context)) {
        QIQI_LOG_WARN(
            "Backup file dialog requires an idle "
            "bound settings window");
        return;
    }
    const UiLanguage language =
        GetSelectedUiLanguageFromCombo(
            hwnd,
            *context);
    std::array<wchar_t, kWin32PathBufferChars> path{};
    if (!importing) {
        wcscpy_s(
            path.data(),
            path.size(),
            L"qiqiime_backup.zip");
    }
    const dialog_detail::FileDialogResult selected =
        dialog_detail::PromptForFile(
            hwnd,
            LocalizedUiText(
                language,
                importing
                    ? L"选择奇奇五笔完整备份"
                    : L"创建配置与词库完整备份",
                importing
                    ? L"Select QiQi complete backup"
                    : L"Create complete settings and "
                      L"dictionary backup"),
            LocalizedUiText(
                language,
                L"奇奇五笔完整备份 (*.zip)\0*.zip\0"
                L"所有文件 (*.*)\0*.*\0",
                L"QiQi complete backup (*.zip)\0*.zip\0"
                L"All files (*.*)\0*.*\0"),
            path,
            importing
                ? dialog_detail::FileDialogMode::Open
                : dialog_detail::FileDialogMode::Save,
            L"zip",
            api);
    if (selected.status ==
        dialog_detail::FileDialogStatus::Failed) {
        context->operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    importing
                        ? std::string_view{
                              "settings.backup-restore"}
                        : std::string_view{
                              "settings.backup-export"},
                .stage = "capture",
                .result =
                    HRESULT_FROM_WIN32(
                        selected.error),
                .retryable = true});
        UpdateSettingsOperationStatus(
            hwnd,
            *context);
        const auto message = std::format(
            L"{}\r\nCommDlgExtendedError: 0x{:08X}",
            LocalizedUiText(
                language,
                L"无法打开备份文件选择窗口。",
                L"Could not open the backup file dialog."),
            selected.error);
        if (!::MessageBoxW(
                hwnd,
                message.c_str(),
                GetUiStrings(language).dlg_title,
                MB_OK | MB_ICONERROR)) {
            QIQI_LOG_ERROR(
                "Backup file-dialog error message "
                "failed (error={})",
                ::GetLastError());
        }
    } else if (selected) {
        if (importing) {
            std::ignore =
                RestoreSettingsBackup(
                    hwnd,
                    path.data());
        } else {
            std::ignore =
                ExportSettingsBackup(
                    hwnd,
                    path.data());
        }
    }
}

} // namespace qiqi::settings_detail
