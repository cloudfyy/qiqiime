// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/settings/internal.h"

#include <string_view>

namespace qiqi::settings_detail {
namespace {

constexpr std::string_view OperationToken(
    SettingsAsyncOperationKind kind) noexcept {
    switch (kind) {
    case SettingsAsyncOperationKind::Save:
        return "settings.save";
    case SettingsAsyncOperationKind::
        PrimaryDictionarySelection:
        return "settings.primary-validation";
    case SettingsAsyncOperationKind::BackupExport:
        return "settings.backup-export";
    case SettingsAsyncOperationKind::BackupRestore:
        return "settings.backup-restore";
    }
    return "settings.operation";
}

constexpr std::string_view InitialStage(
    SettingsAsyncOperationKind kind) noexcept {
    return kind ==
                SettingsAsyncOperationKind::
                    BackupExport ||
            kind ==
                SettingsAsyncOperationKind::
                    BackupRestore
        ? std::string_view{"transfer"}
        : std::string_view{"validation"};
}

std::wstring_view OperationText(
    std::string_view operation,
    UiLanguage language) noexcept {
    const bool english =
        ResolveUiLanguage(language) ==
        UiLanguage::EnUs;
    if (operation == "settings.save") {
        return english ? L"Save settings" : L"保存设置";
    }
    if (operation ==
        "settings.primary-validation") {
        return english
            ? L"Primary dictionary validation"
            : L"主词库校验";
    }
    if (operation ==
        "settings.backup-export") {
        return english ? L"Backup export" : L"备份导出";
    }
    if (operation ==
        "settings.backup-restore") {
        return english
            ? L"Backup restore"
            : L"备份恢复";
    }
    return english ? L"Settings operation" : L"设置操作";
}

} // namespace

uint64_t AllocateSettingsWindowGeneration() noexcept {
    return AllocateToolWindowGeneration();
}

ToolOperationIdentity BeginSettingsAsyncOperation(
    DialogContext& context,
    SettingsAsyncOperationKind kind) noexcept {
    if (IsSettingsOperationInProgress(context) ||
        !context.async_mailbox) {
        return {};
    }
    const auto identity =
        context.operation_state.Begin(
            context.window_generation,
            OperationToken(kind),
            InitialStage(kind));
    if (identity.operation_id != 0) {
        context.active_operation_kind = kind;
    }
    return identity;
}

bool IsCurrentSettingsAsyncOperation(
    const DialogContext& context,
    ToolOperationIdentity identity) noexcept {
    return context.operation_state.IsCurrent(
        identity);
}

bool FinishSettingsAsyncOperation(
    DialogContext& context,
    ToolOperationIdentity identity,
    ToolOperationOutcome outcome) noexcept {
    return context.operation_state.Finish(
        identity,
        outcome);
}

bool IsSettingsOperationInProgress(
    const DialogContext& context) noexcept {
    return context.modal_interaction_in_progress ||
        context.operation_state.Running();
}

void UpdateSettingsOperationStatus(
    HWND hwnd,
    const DialogContext& context) noexcept {
    std::wstring text;
    try {
        const auto& outcome =
            context.operation_state.Outcome();
        text = FormatToolOperationStatus(
            OperationText(
                outcome.operation,
                GetSelectedUiLanguageFromCombo(
                    hwnd,
                    context)),
            outcome,
            GetSelectedUiLanguageFromCombo(
                hwnd,
                context));
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "Settings operation status "
            "formatting ran out of memory");
        return;
    } catch (...) {
        QIQI_LOG_ERROR(
            "Settings operation status "
            "formatting failed unexpectedly");
        return;
    }
    if (!::SetDlgItemTextW(
            hwnd,
            kIdLblOperationStatus,
            text.c_str())) {
        QIQI_LOG_WARN(
            "Settings operation status update "
            "failed (error={})",
            ::GetLastError());
    }
}

} // namespace qiqi::settings_detail
