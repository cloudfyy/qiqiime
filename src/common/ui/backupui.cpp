// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/ui/backupui.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"

#include <gsl/gsl>
#include <format>
#include <optional>

namespace qiqi {
namespace {

constexpr std::string_view BackupStageToken(
    BackupRestoreStage stage) noexcept {
    switch (stage) {
    case BackupRestoreStage::Read:
        return "read";
    case BackupRestoreStage::Validate:
        return "validation";
    case BackupRestoreStage::Prepare:
        return "prepare";
    case BackupRestoreStage::UserDictionary:
        return "dictionary";
    case BackupRestoreStage::PhraseFrequency:
        return "phrases";
    case BackupRestoreStage::CustomDictionary:
        return "primary-publish";
    case BackupRestoreStage::Config:
        return "configuration";
    case BackupRestoreStage::Refresh:
        return "refresh";
    case BackupRestoreStage::Complete:
        return "refresh";
    }
    return "transfer";
}

} // namespace

std::optional<BackupConflictMode>
PromptBackupRestoreConflictMode(
    HWND owner,
    UiLanguage language) noexcept {
    const int choice = ::MessageBoxW(
        owner,
        LocalizedUiText(
            language,
            L"请选择恢复方式：\r\n"
            L"• 点击“是”：合并模式（保留现有用户词库与词组排序，合并备份项）\r\n"
            L"• 点击“否”：覆盖模式（用备份完全替换现有用户词库与词组排序）\r\n"
            L"• 如备份含自定义主词库，将使用备份副本并保存到本机用户数据目录\r\n"
            L"• 校验通过后配置与数据立即恢复；已应用部分不会全局回滚\r\n"
            L"• 点击“取消”：中止恢复",
            L"Choose restore conflict mode:\r\n"
            L"• Yes: Merge (keep existing user words & phrase ordering, merge backup items)\r\n"
            L"• No: Replace (overwrite existing user dictionary & phrase ordering with backup)\r\n"
            L"• A bundled custom primary dictionary is restored into this user's data directory\r\n"
            L"• Configuration and data are restored immediately after validation; applied changes are not globally rolled back\r\n"
            L"• Cancel: Abort restore"),
        LocalizedUiText(
            language,
            L"恢复配置与词库备份",
            L"Restore settings and dictionary backup"),
        MB_YESNOCANCEL |
            MB_ICONQUESTION |
            MB_DEFBUTTON1);
    if (choice == IDYES) {
        return BackupConflictMode::Merge;
    }
    if (choice == IDNO) {
        return BackupConflictMode::Replace;
    }
    if (choice == IDCANCEL) {
        return std::nullopt;
    }
    QIQI_LOG_ERROR(
        "Backup restore conflict dialog failed "
        "(error={})",
        ::GetLastError());
    return std::nullopt;
}

std::wstring FormatBackupRestoreMessage(
    const BackupRestoreResult& result,
    UiLanguage language) {
    const auto text =
        [language](
            const wchar_t* zh,
            const wchar_t* en) noexcept {
            return LocalizedUiText(
                language, zh, en);
        };
    if (result.status ==
            BackupRestoreStatus::Success &&
        result.refresh_error == S_OK) {
        return std::format(
            L"{} ({}: {}, {}: {})",
            text(
                L"已恢复备份",
                L"Backup restored"),
            text(
                L"词库规则",
                L"Dictionary rules"),
            result.summary.user_entries_applied,
            text(
                L"词组排序",
                L"Phrase ordering"),
            result.summary.phrase_freq_applied);
    }
    const wchar_t* stage = L"";
    switch (result.stage) {
    case BackupRestoreStage::Read:
        stage = text(L"读取", L"read");
        break;
    case BackupRestoreStage::Validate:
        stage =
            text(L"校验", L"validation");
        break;
    case BackupRestoreStage::Prepare:
        stage =
            text(L"准备", L"preparation");
        break;
    case BackupRestoreStage::UserDictionary:
        stage =
            text(L"词库规则", L"dictionary");
        break;
    case BackupRestoreStage::PhraseFrequency:
        stage = text(
            L"词组排序",
            L"phrase ordering");
        break;
    case BackupRestoreStage::CustomDictionary:
        stage = text(
            L"自定义主词库",
            L"custom primary dictionary");
        break;
    case BackupRestoreStage::Config:
        stage = text(
            L"配置",
            L"configuration");
        break;
    case BackupRestoreStage::Refresh:
        stage =
            text(L"刷新", L"refresh");
        break;
    case BackupRestoreStage::Complete:
        break;
    }
    std::wstring message = std::format(
        L"{} ({}; {}: {}, {}: {}; 0x{:08X})",
        result.status ==
                BackupRestoreStatus::Partial
            ? text(
                L"备份恢复未完成；"
                L"可能已应用部分更改",
                L"Backup restore incomplete; "
                L"changes may already have "
                L"been applied")
            : text(
                L"恢复备份失败",
                L"Backup restore failed"),
        stage,
        text(
            L"成功操作",
            L"Succeeded operations"),
        result.operations_succeeded,
        text(
            L"失败操作",
            L"Failed operations"),
        result.operations_failed,
        gsl::narrow_cast<uint32_t>(
            result.error));
    if (FAILED(result.refresh_error)) {
        message += std::format(
            L" {} (0x{:08X})",
            text(
                L"刷新失败；"
                L"当前显示可能不完整",
                L"Refresh failed; the "
                L"displayed view may be "
                L"incomplete"),
            gsl::narrow_cast<uint32_t>(
                result.refresh_error));
    }
    return message;
}

ToolOperationOutcome
BackupRestoreOperationOutcome(
    std::string_view operation,
    const BackupRestoreResult& result) noexcept {
    ToolOperationOutcome outcome{
        .status =
            result.status ==
                    BackupRestoreStatus::Success
                ? ToolOperationStatus::Succeeded
                : result.status ==
                        BackupRestoreStatus::Partial
                    ? ToolOperationStatus::Partial
                    : ToolOperationStatus::Failed,
        .operation = operation,
        .stage =
            BackupStageToken(
                result.stage),
        .result = result.error,
        .impact = {
            .succeeded =
                result.operations_succeeded,
            .failed =
                result.operations_failed,
            .effects_possible =
                result.effects_possible},
        .retryable =
            result.status !=
            BackupRestoreStatus::Success};
    if (result.summary.config_restored) {
        gsl::at(
            outcome.completed_stages,
            0) =
            "configuration";
    }
    if (result.summary
            .custom_primary_dict_restored) {
        gsl::at(
            outcome.completed_stages,
            1) =
            "primary-publish";
    }
    if (outcome.status !=
        ToolOperationStatus::Succeeded) {
        gsl::at(
            outcome.failed_stages,
            0) =
            BackupStageToken(result.stage);
    }
    return outcome;
}

} // namespace qiqi
