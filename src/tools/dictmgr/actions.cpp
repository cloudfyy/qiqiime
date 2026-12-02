// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/dictmgr/internal.h"
#include "common/ui/uiutil.h"

#include <gsl/gsl>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace qiqi::dict_manager {
using enum ControlId;
namespace {
std::optional<bool> delete_confirmation_override_for_test;

std::optional<DictRecordIdentity> FindResultIdentity(
    const DictManagerModel& model,
    std::wstring_view code,
    std::wstring_view word,
    std::initializer_list<DictEntrySource> sources) {
    for (const DictEntrySource source : sources) {
        if (const auto identity =
                model.FindIdentity(
                    source,
                    code,
                    word)) {
            return identity;
        }
    }
    return std::nullopt;
}
} // namespace

void SetDeleteConfirmationOverrideForTest(
    std::optional<bool> accepted) noexcept {
    delete_confirmation_override_for_test = accepted;
}

std::wstring FormatDeleteConfirmationText(
    std::span<const DictRecord> records,
    UiLanguage language) {
    size_t remove_user = 0;
    size_t unpin = 0;
    size_t unblock = 0;
    size_t reset_phrase = 0;
    size_t block_system = 0;
    for (const auto& record : records) {
        switch (record.source) {
        case DictEntrySource::UserDict:
            ++remove_user;
            break;
        case DictEntrySource::Pinned:
            ++unpin;
            break;
        case DictEntrySource::Blocked:
            ++unblock;
            break;
        case DictEntrySource::PhraseFreq:
            ++reset_phrase;
            break;
        case DictEntrySource::PrimaryDict:
        case DictEntrySource::ExtraDict:
            ++block_system;
            break;
        default:
            break;
        }
    }
    const bool english =
        ResolveUiLanguage(language) ==
        UiLanguage::EnUs;
    auto text = english
        ? std::format(
              L"Apply the following effects to {} selected "
              L"record(s)?\n",
              records.size())
        : std::format(
              L"将对所选 {} 条记录应用以下操作：\n",
              records.size());
    const auto append = [&text, english](
                            size_t count,
                            std::wstring_view zh,
                            std::wstring_view en) {
        if (count == 0) return;
        text += std::format(
            L"• {}: {}\n",
            english ? en : zh,
            count);
    };
    append(
        remove_user,
        L"从用户词库永久删除",
        L"Delete from the user dictionary");
    append(
        unpin,
        L"取消固定，词条仍保留",
        L"Unpin; keep the underlying word");
    append(
        unblock,
        L"取消屏蔽，恢复系统候选",
        L"Unblock; restore the system candidate");
    append(
        reset_phrase,
        L"移除动态词组排序",
        L"Remove dynamic phrase ordering");
    append(
        block_system,
        L"屏蔽系统词（原词库文件不变）",
        L"Block system words without changing dictionary files");
    return text;
}

void DictManagerWindow::Impl::AutoFillCodeFromWord() {
    if (!editor.CanExecute(EditorCommand::AutoCode)) return;
    const std::wstring word = ReadWindowTextString(Child(EditWordInput));
    const std::wstring auto_code = model.ComputeAutoCode(word);
    updating_editor = true;
    const auto restore = gsl::finally([this]() noexcept { updating_editor = false; });
    ::SetWindowTextW(Child(EditCodeInput), auto_code.c_str());
    UpdateEditorState();
}

void DictManagerWindow::Impl::ExecuteAddOrUpdate() {
    if (!editor.CanExecute(EditorCommand::Save) || ime_composing) return;
    const auto previous = CaptureListContext();
    UpdateEditorState();
    if (editor.PrepareSave(model.Records()) == EditorSaveAction::Unchanged) {
        CancelEditing();
        last_message = Text(L"内容未修改，无需保存。", L"No changes to save.");
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Succeeded,
                .operation =
                    "dictionary.save",
                .stage = "persistence"});
        UpdateStatus();
        return;
    }
    if (editor.Code().empty() && !editor.Word().empty() && editor.WantsAutomaticCode()) {
        AutoFillCodeFromWord();
    }
    if (model.PollExternalChanges()) {
        RebuildRows(previous);
    }
    const auto action = editor.PrepareSave(model.Records());
    if (action == EditorSaveAction::MissingOriginal) {
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "dictionary.save",
                .stage = "validation",
                .result = HRESULT_FROM_WIN32(
                    ERROR_FILE_NOT_FOUND),
                .retryable = true});
        last_message = Text(L"原词条已被其他进程修改或删除；草稿已保留，请取消后重新编辑。",
            L"The original entry changed or was removed externally; draft preserved. Cancel and edit again.");
        UpdateStatus();
        return;
    }
    HRESULT save_hr = E_UNEXPECTED;
    if (action == EditorSaveAction::ReplaceUser) {
        const auto* original = editor.Original();
        save_hr = model.ReplaceUserEntryResult(original->code, original->word, editor.Code(), editor.Word());
    } else {
        save_hr = model.AddOrUpdateUserEntryResult(editor.Code(), editor.Word());
    }
    const bool ok = log::CheckHResult(save_hr, "DictManager::SaveWord");
    const auto saved_identity =
        ok
        ? model.FindIdentity(
              DictEntrySource::UserDict,
              editor.Code(),
              editor.Word())
        : std::nullopt;
    editor.CompleteSave(ok);
    if (!ok) {
        const bool permission_denied =
            save_hr == E_ACCESSDENIED || save_hr == HRESULT_FROM_WIN32(ERROR_PRIVILEGE_NOT_HELD) ||
            save_hr == HRESULT_FROM_WIN32(ERROR_WRITE_PROTECT);
        last_message = std::format(L"{} (HRESULT=0x{:08X})",
            permission_denied
                ? Text(L"保存失败：访问被拒绝或写保护，草稿已保留。请检查词库及同步目录权限、只读属性和文件占用，或改用当前用户可写的词库目录。",
                       L"Save failed: access denied or write-protected. Draft preserved. Check dictionary/sync permissions, read-only attributes and file locks, or use a writable user directory.")
                : Text(L"保存失败，草稿已保留；请检查编码、词条及外部更改。",
                       L"Save failed; draft preserved. Check code, word and external changes."),
            gsl::narrow_cast<unsigned int>(save_hr));
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "dictionary.save",
                .stage = "persistence",
                .result = save_hr,
                .retryable = true});
    } else {
        editing_row = -1;
        last_message = Text(L"已保存用户词条并同步", L"Saved user entry and synchronized");
        RebuildRows(
            previous,
            saved_identity,
            true,
            true);
        UpdateCommandState();
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Succeeded,
                .operation =
                    "dictionary.save",
                .stage = "persistence",
                .impact = {
                    .succeeded = 1}});
    }
    UpdateStatus();
}

void DictManagerWindow::Impl::ExecutePinSelected() {
    const auto* record = model.FindById(selected_id);
    if (!record) {
        last_message = Text(L"请先选择词条。", L"Select an entry first.");
        UpdateStatus();
        return;
    }
    const auto previous = CaptureListContext();
    const auto code = record->code;
    const auto word = record->word;
    const bool pinned = record->source == DictEntrySource::Pinned;
    const HRESULT result =
        pinned
            ? model.UnpinUserEntryResult(
                  record->code,
                  record->word)
            : model.PinUserEntryResult(
                  record->code,
                  record->word);
    if (SUCCEEDED(result)) {
        last_message = pinned ? Text(L"已取消固定置顶并同步", L"Unpinned entry and synchronized")
            : Text(L"已固定置顶并同步", L"Pinned entry to top and synchronized");
        const auto preferred =
            pinned
            ? FindResultIdentity(
                  model,
                  code,
                  word,
                  {
                      DictEntrySource::UserDict,
                      DictEntrySource::PrimaryDict,
                      DictEntrySource::ExtraDict,
                  })
            : model.FindIdentity(
                  DictEntrySource::Pinned,
                  code,
                  word);
        RebuildRows(
            previous,
            preferred);
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Succeeded,
                .operation =
                    "dictionary.pin",
                .stage = "persistence",
                .impact = {
                    .succeeded = 1}});
    } else {
        last_message = Text(L"固定置顶失败（请检查五笔编码与词条）", L"Failed to pin entry");
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "dictionary.pin",
                .stage = "persistence",
                .result = result,
                .retryable = true});
    }
    UpdateStatus();
}

void DictManagerWindow::Impl::ExecuteDeleteSelected() {
    const auto selected = CollectSelectedRecords();
    ExecuteDeleteRecords(selected);
}

void DictManagerWindow::Impl::ExecuteDeleteRecords(std::span<const DictRecord> records) {
    if (records.empty()) {
        last_message = Text(L"请先勾选或选择词条。", L"Check or select an entry first.");
        UpdateStatus();
        return;
    }
    const auto message_before_prompt = last_message;
    if (!ConfirmDeleteRecords(records)) {
        if (last_message == message_before_prompt) {
            last_message = Text(
                L"已取消删除/屏蔽操作，词库未更改。",
                L"Delete/block operation cancelled; no dictionary changes.");
        }
        UpdateStatus();
        return;
    }
    const auto previous = CaptureListContext();
    size_t changed_count = 0;
    const HRESULT result = model.DeleteRecordsResult(records, changed_count);
    std::optional<DictRecordIdentity> preferred;
    if (records.size() == 1) {
        const auto& record = records.front();
        switch (record.source) {
        case DictEntrySource::Pinned:
            preferred = FindResultIdentity(
                model,
                record.code,
                record.word,
                {
                    DictEntrySource::UserDict,
                    DictEntrySource::PrimaryDict,
                    DictEntrySource::ExtraDict,
                });
            break;
        case DictEntrySource::Blocked:
            preferred = FindResultIdentity(
                model,
                record.code,
                record.word,
                {
                    DictEntrySource::PrimaryDict,
                    DictEntrySource::ExtraDict,
                });
            break;
        case DictEntrySource::PrimaryDict:
        case DictEntrySource::ExtraDict:
            preferred = model.FindIdentity(
                DictEntrySource::Blocked,
                record.code,
                record.word);
            break;
        default:
            break;
        }
    }
    if (SUCCEEDED(result)) {
        last_message = std::format(
            L"{}: {}",
            Text(L"已处理（删除/屏蔽/恢复）记录数", L"Processed (deleted/blocked/restored) records"),
            changed_count);
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Succeeded,
                .operation =
                    "dictionary.delete",
                .stage = "persistence",
                .impact = {
                    .succeeded =
                        changed_count,
                    .failed = 0}});
    } else {
        last_message = std::format(L"{}: {}; {}: {} (HRESULT=0x{:08X})",
            Text(L"已处理", L"Processed"), changed_count,
            Text(L"失败", L"Failed"), records.size() - changed_count, gsl::narrow_cast<unsigned int>(result));
        const HRESULT refreshed = model.ReloadAllResult();
        if (FAILED(refreshed)) {
            std::ignore = log::CheckHResult(refreshed, "DictManager::Delete refresh");
            last_message += std::format(L" | {} (HRESULT=0x{:08X})",
                Text(L"词库刷新失败", L"Dictionary refresh failed"), gsl::narrow_cast<unsigned int>(refreshed));
        }
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    changed_count != 0
                        ? ToolOperationStatus::
                              Partial
                        : ToolOperationStatus::
                              Failed,
                .operation =
                    "dictionary.delete",
                .stage =
                    "persistence",
                .result = result,
                .impact = {
                    .succeeded =
                        changed_count,
                    .failed =
                        records.size() -
                            changed_count,
                    .effects_possible =
                        changed_count != 0},
                .failed_stages =
                    {"dictionary"},
                .retryable = true});
    }
    RebuildRows(previous, preferred);
    UpdateStatus();
}

bool DictManagerWindow::Impl::ConfirmDeleteRecords(
    std::span<const DictRecord> records) {
    if (delete_confirmation_override_for_test) {
        return *delete_confirmation_override_for_test;
    }
    const auto english =
        ResolveUiLanguage(ui_language) ==
        UiLanguage::EnUs;
    const auto content =
        FormatDeleteConfirmationText(
            records,
            ui_language);
    const TASKDIALOG_BUTTON apply{
        IDYES,
        english ? L"Apply" : L"应用",
    };
#pragma warning(suppress : 26476)
    TASKDIALOGCONFIG dialog{};
    dialog.cbSize = sizeof(dialog);
    dialog.hwndParent = hwnd;
    dialog.dwFlags =
        TDF_ALLOW_DIALOG_CANCELLATION |
        TDF_POSITION_RELATIVE_TO_WINDOW |
        TDF_SIZE_TO_CONTENT;
    dialog.pszWindowTitle =
        GetUiStrings(ui_language)
            .dict_manager_name;
    dialog.pszMainIcon = TD_WARNING_ICON;
    dialog.pszMainInstruction =
        english
        ? L"Confirm dictionary record changes"
        : L"确认词典记录更改";
    dialog.pszContent = content.c_str();
    dialog.cButtons = 1;
    dialog.pButtons = &apply;
    dialog.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    dialog.nDefaultButton = IDCANCEL;
    int button = IDCANCEL;
    const HRESULT result =
        ::TaskDialogIndirect(
            &dialog,
            &button,
            nullptr,
            nullptr);
    if (FAILED(result)) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Dictionary,
            "DictManager delete confirmation failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(result));
        last_message = std::format(
            L"{} (HRESULT=0x{:08X})",
            Text(
                L"无法显示删除/屏蔽确认；操作已取消。",
                L"Could not show the delete/block confirmation; operation cancelled."),
            gsl::narrow_cast<unsigned int>(result));
        UpdateStatus();
        return false;
    }
    return button == IDYES;
}

void DictManagerWindow::Impl::ExecutePromoteSelected() {
    const auto* record = model.FindById(selected_id);
    if (!record) {
        last_message = Text(L"请先选择词条。", L"Select an entry first.");
        UpdateStatus();
        return;
    }
    const auto previous = CaptureListContext();
    const auto code = record->code;
    const auto word = record->word;
    const HRESULT result =
        model.PromotePhraseFrequencyResult(
            record->code,
            record->word);
    if (SUCCEEDED(result)) {
        last_message = Text(L"已将词组置前并同步", L"Prioritized phrase and synchronized");
        RebuildRows(
            previous,
            model.FindIdentity(
                DictEntrySource::PhraseFreq,
                code,
                word));
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Succeeded,
                .operation =
                    "dictionary.promote",
                .stage = "persistence",
                .impact = {
                    .succeeded = 1}});
    } else {
        last_message = Text(L"词组置前仅支持双字及以上词组", L"Prioritizing requires a multi-character phrase");
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "dictionary.promote",
                .stage = "validation",
                .result = result,
                .retryable = true});
    }
    UpdateStatus();
}

void DictManagerWindow::Impl::ExecuteClearFrequencies() {
    const auto previous = CaptureListContext();
    const HRESULT result =
        model.ClearAllPhraseFrequenciesResult();
    if (SUCCEEDED(result)) {
        last_message = Text(L"已重置全部词组排序", L"Reset all phrase ordering");
        RebuildRows(previous);
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Succeeded,
                .operation =
                    "dictionary.promote",
                .stage = "persistence",
                .impact = {
                    .succeeded = 1}});
    } else {
        last_message = Text(L"重置词组排序失败", L"Failed to reset phrase ordering");
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "dictionary.promote",
                .stage = "persistence",
                .result = result,
                .retryable = true});
    }
    UpdateStatus();
}

void DictManagerWindow::Impl::CopySelection() {
    const auto items = CollectSelectedRecords();
    if (items.empty()) return;
    const auto text = FormatRecordsForClipboard(items);
    const ULONG error = CopyTextToClipboard(hwnd, text);
    if (error != ERROR_SUCCESS) {
        Failure(Text(L"复制到剪贴板失败", L"Copy to clipboard failed"), error);
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Failed,
                .operation =
                    "dictionary.copy",
                .stage = "clipboard",
                .result =
                    HRESULT_FROM_WIN32(error),
                .retryable = true});
    } else {
        last_message = std::format(L"{}: {}", Text(L"已复制词条数", L"Copied entries"), items.size());
        operation_state.Set(
            ToolOperationOutcome{
                .status =
                    ToolOperationStatus::Succeeded,
                .operation =
                    "dictionary.copy",
                .stage = "clipboard",
                .impact = {
                    .succeeded =
                        items.size()}});
    }
    UpdateStatus();
}

void DictManagerWindow::Impl::ShowListContextMenu(POINT screen_pt) {
    screen_pt = ResolveListViewContextMenuPoint(Child(List), screen_pt, theme);
    const auto selected = CollectSelectedRecords();
    const bool has_sel = !selected.empty();
    std::vector<ToolCommand> commands;
    for (const auto id : {Copy, SelectAll, Pin, Promote, Delete}) {
        const bool enabled = (id == SelectAll ? !rows.empty() : has_sel) && CanExecute(id);
        commands.push_back({gsl::narrow_cast<UINT>(std::to_underlying(id)), CommandText(id), ToolIcon::None, enabled});
    }
    const UINT cmd = command_ui.TrackContextMenu(hwnd, screen_pt, commands, theme);
    if (cmd) Command(cmd, 0);
}

} // namespace qiqi::dict_manager
