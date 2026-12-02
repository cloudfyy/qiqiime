// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/dictmgr/internal.h"
#include "common/ui/dialog.h"
#include "tools/dictmgr/sources.h"

#include <gsl/gsl>
#include <format>
#include <utility>

namespace qiqi::dict_manager {
using enum ControlId;

namespace {
std::optional<DirtyDraftFocusDecision> dirty_draft_focus_decision_override_for_test;
} // namespace

void SetDirtyDraftFocusDecisionOverrideForTest(
    std::optional<DirtyDraftFocusDecision> decision) noexcept {
    dirty_draft_focus_decision_override_for_test = decision;
}

DirtyDraftFocusDecision
DictManagerWindow::Impl::PromptDirtyDraftFocusDecision() {
    if (dirty_draft_focus_decision_override_for_test) {
        return *dirty_draft_focus_decision_override_for_test;
    }
    const auto english = ResolveUiLanguage(ui_language) == UiLanguage::EnUs;
    std::array<TASKDIALOG_BUTTON, 3> buttons{{
        {IDYES, english ? L"Save" : L"保存"},
        {IDNO, english ? L"Discard" : L"放弃"},
        {IDCANCEL, english ? L"Keep draft" : L"保留草稿"},
    }};
#pragma warning(suppress : 26476) // Win32 requires this union-backed descriptor.
    TASKDIALOGCONFIG dialog{};
    dialog.cbSize = sizeof(dialog);
    dialog.hwndParent = hwnd;
    dialog.dwFlags =
        TDF_ALLOW_DIALOG_CANCELLATION |
        TDF_POSITION_RELATIVE_TO_WINDOW |
        TDF_SIZE_TO_CONTENT;
    dialog.pszWindowTitle =
        GetUiStrings(ui_language).dict_manager_name;
    dialog.pszMainIcon = TD_WARNING_ICON;
    dialog.pszMainInstruction =
        english
        ? L"Save the current dictionary edit?"
        : L"保存当前词典编辑吗？";
    dialog.pszContent =
        english
        ? L"Saving applies this edit before changing the filter. "
          L"Keep draft returns to the editor. Discard removes only "
          L"the unsaved edit."
        : L"“保存”会先写入当前编辑再切换筛选；"
          L"“保留草稿”返回编辑器；“放弃”只丢弃尚未保存的编辑。";
    dialog.cButtons =
        gsl::narrow_cast<UINT>(buttons.size());
    dialog.pButtons = buttons.data();
    dialog.nDefaultButton = IDCANCEL;
    int selected = IDCANCEL;
    const HRESULT prompted =
        ::TaskDialogIndirect(
            &dialog, &selected, nullptr, nullptr);
    if (FAILED(prompted)) {
        QIQI_LOG_CAT_ERROR(
            log::Keyword::Dictionary,
            "DictManager dirty-edit prompt failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(prompted));
        last_message = std::format(
            L"{} (HRESULT=0x{:08X})",
            Text(
                L"无法显示草稿提示，编辑已保留。",
                L"Could not show the draft prompt; the edit is preserved."),
            gsl::narrow_cast<unsigned int>(prompted));
        UpdateStatus();
        return DirtyDraftFocusDecision::KeepDraft;
    }
    if (selected == IDYES) {
        return DirtyDraftFocusDecision::Save;
    }
    if (selected == IDNO) {
        return DirtyDraftFocusDecision::Discard;
    }
    return DirtyDraftFocusDecision::KeepDraft;
}

void DictManagerWindow::Impl::HandleFilterFocus(ControlId target) {
    if (!editor.Active()) return;
    UpdateEditorState();
    if (!editor.Dirty()) {
        CancelEditing(false);
        return;
    }
    const auto decision =
        PromptDirtyDraftFocusDecision();
    if (decision == DirtyDraftFocusDecision::Discard) {
        CancelEditing(false);
        ::SetFocus(Child(target));
        return;
    }
    if (decision == DirtyDraftFocusDecision::Save) {
        ExecuteAddOrUpdate();
        if (!editor.Active()) {
            ::SetFocus(Child(target));
            return;
        }
    } else {
        last_message = Text(
            L"草稿已保留；可继续编辑、保存或按 Esc 取消。",
            L"Draft preserved; continue editing, save, or press Esc to cancel.");
        UpdateStatus();
    }
    if (editing_row >= 0) {
        ListView_EnsureVisible(
            Child(List),
            editing_row,
            FALSE);
    }
    PositionEditor();
    ::SetFocus(Child(last_editor_focus));
}

void DictManagerWindow::Impl::Command(int id, int notification) {
    if (!CanExecute(gsl::narrow_cast<ControlId>(id))) {
        if (editor.Active()) {
            last_message = Text(L"请先保存当前编辑，或按 Esc 取消。", L"Save the current edit or press Esc to cancel first.");
            UpdateStatus();
        }
        return;
    }
    switch (gsl::narrow_cast<ControlId>(id)) {
    case NewWord:
        BeginNew();
        break;
    case CancelEdit:
        CancelEditing();
        break;
    case Reload: {
        const auto previous = CaptureListContext();
        const HRESULT reloaded = model.ReloadAllResult();
        RebuildRows(previous);
        if (reloaded == S_OK) {
            last_message = Text(
                L"已重新加载词库与词组排序",
                L"Reloaded dictionaries and phrase ordering");
            operation_state.Set(
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Succeeded,
                    .operation =
                        "dictionary.reload",
                    .stage =
                        "refresh",
                    .impact = {
                        .succeeded =
                            model.Records()
                                .size()}});
        } else {
            std::ignore = log::CheckHResult(
                reloaded,
                "DictManager::Reload");
            last_message = std::format(
                L"{} (HRESULT=0x{:08X})",
                model.Records().empty()
                    ? Text(
                        L"词库刷新失败，未加载可用记录。",
                        L"Reload failed; no usable records were loaded.")
                    : Text(
                        L"词库已部分加载；可用记录已显示，请检查失败来源。",
                        L"Reload partially succeeded; available records are shown. "
                        L"Check the failed source."),
                gsl::narrow_cast<unsigned int>(reloaded));
            operation_state.Set(
                ToolOperationOutcome{
                    .status =
                        model.Records().empty()
                            ? ToolOperationStatus::
                                  Failed
                            : ToolOperationStatus::
                                  Partial,
                    .operation =
                        "dictionary.reload",
                    .stage =
                        "refresh",
                    .result = reloaded,
                    .impact = {
                        .succeeded =
                            model.Records()
                                .size(),
                        .failed = 1},
                    .failed_stages =
                        {"refresh"},
                    .retryable = true});
        }
        UpdateStatus();
        break;
    }
    case Copy:
        CopySelection();
        break;
    case SelectAll:
        SelectAllRows();
        break;
    case Exit:
        ::SendMessageW(hwnd, WM_CLOSE, 0, 0);
        break;
    case SelectPrimaryDict:
        SelectPrimaryDictDialog();
        break;
    case RestoreDefaultPrimaryDict:
        ExecuteRestoreDefaultPrimaryDict();
        break;
    case Import:
        ImportUserDictDialog();
        break;
    case ImportSources:
    {
        const auto previous = CaptureListContext();
        if (!ShowImportSourcesDialog(instance, hwnd, model, ui_language)) {
            last_message = Text(L"来源窗口未完成操作，请检查诊断后重试。",
                L"Source window did not complete; check diagnostics before retrying.");
            operation_state.Set(
                ToolOperationOutcome{
                    .status =
                        ToolOperationStatus::
                            Failed,
                    .operation =
                        "dictionary.import",
                    .stage =
                        "dictionary",
                    .result = E_UNEXPECTED,
                    .retryable = true});
        }
        RebuildRows(previous);
        UpdateStatus();
        break;
    }
    case Export:
        ExportSnapshotDialog();
        break;
    case Backup:
        BackupBundleDialog();
        break;
    case Restore:
        RestoreBundleDialog();
        break;
    case ClearFreq:
        ExecuteClearFrequencies();
        break;
    case About:
        std::ignore = ShowAboutDialog(instance, hwnd, ui_language, true);
        break;
    case SourceCombo:
        if (notification == CBN_SETFOCUS) {
            HandleFilterFocus(SourceCombo);
            return;
        }
        if (!editor.Active() && !updating_filters && notification == CBN_SELCHANGE) {
            ::KillTimer(hwnd, kSearchFilterTimerId);
            Refilter();
        }
        break;
    case SearchEdit:
        if (notification == EN_SETFOCUS) {
            HandleFilterFocus(SearchEdit);
            return;
        }
        if (!editor.Active() && !updating_filters && notification == EN_CHANGE) {
            ScheduleRefilter();
        }
        break;
    case EditWordInput:
        if (editor.Active() && !updating_editor && notification == EN_CHANGE) {
            if (editor.WantsAutomaticCode()) AutoFillCodeFromWord();
            else UpdateEditorState();
        }
        break;
    case EditCodeInput:
        if (editor.Active() && !updating_editor && notification == EN_CHANGE) {
            UpdateEditorState(CodeChange::Manual);
        }
        break;
    case AutoCode:
        AutoFillCodeFromWord();
        break;
    case SaveWord:
        ExecuteAddOrUpdate();
        break;
    case Pin:
        ExecutePinSelected();
        break;
    case Delete:
        ExecuteDeleteSelected();
        break;
    case Promote:
        ExecutePromoteSelected();
        break;
    case LanguageAuto:
    case LanguageZh:
    case LanguageEn:
    case LanguageFollowIme:
        if (id == std::to_underlying(LanguageFollowIme)) language_override.reset();
        else language_override = gsl::narrow_cast<UiLanguage>(id - std::to_underlying(LanguageAuto));
        RefreshDisplay(LoadConfig(), true);
        break;
    default:
        break;
    }
}

} // namespace qiqi::dict_manager
