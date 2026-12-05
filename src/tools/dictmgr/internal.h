// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "tools/dictmgr/window.h"
#include "tools/dictmgr/model.h"
#include "tools/dictmgr/editor.h"
#include "common/ui/controls.h"
#include "common/ui/toolop.h"
#include "common/ui/configwnd.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"
#include "common/ui/toolbar.h"
#include "common/ui/window.h"

#include <commctrl.h>
#include <array>
#include <optional>
#include <uxtheme.h>

namespace qiqi::dict_manager {

struct DictListThemeTraits {
    using HandleType = HTHEME;
    static constexpr HandleType Invalid() noexcept {
        return nullptr;
    }
    static constexpr bool IsValid(
        const HandleType& theme) noexcept {
        return theme != nullptr;
    }
    static void Close(HandleType theme) noexcept {
        std::ignore =
            ::CloseThemeData(theme);
    }
};

using ScopedDictListTheme =
    ScopedHandle<DictListThemeTraits>;

inline constexpr UINT_PTR kRefreshTimerId = 1;
inline constexpr UINT_PTR kSearchFilterTimerId = 2;
inline constexpr UINT kRefreshIntervalMs = 500;
inline constexpr UINT kSearchFilterDelayMs = 150;

std::wstring FormatWindowTitle(UiLanguage language);
[[noreturn]] void ThrowUiError(const char* operation, DWORD error);

namespace dict_manager_layout {
inline constexpr SIZE kInitialWindowSize{1020, 680};
inline constexpr int kWindowMargin = 12;
inline constexpr int kControlGap = 4;
inline constexpr int kComfortControlGap = 8;
inline constexpr int kFilterGroupGap = 13;
inline constexpr int kSourceLabelWidth = 56;
inline constexpr int kSourceComboWidth = 165;
inline constexpr int kComboDropDownHeight = 220;
inline constexpr int kSearchLabelWidth = 64;
inline constexpr int kSearchMinimumWidth = 120;
inline constexpr int kMinimumWindowWidth = 920;
inline constexpr int kMinimumWindowHeight = 560;
inline constexpr int kLabelHeight = 24;
inline constexpr RECT kSourceLabel{kWindowMargin, 4, kWindowMargin + 56, 4 + kLabelHeight};
inline constexpr RECT kSourceCombo{
    kSourceLabel.right + kControlGap, 0, kSourceLabel.right + kControlGap + 165, 220};
inline constexpr RECT kSearchLabel{
    kSourceCombo.right + 13, kSourceLabel.top,
    kSourceCombo.right + 13 + 64, kSourceLabel.top + kLabelHeight};
inline constexpr int kSearchEditLeft = kSearchLabel.right + kControlGap;
inline constexpr int kSearchEditRightReserve = kSearchEditLeft + kWindowMargin;
inline constexpr int kSearchEditHeight = 28;
inline constexpr int kFilterSectionHeight = 40;
inline constexpr int kListMinimumHeight = 80;
inline constexpr int kListBottomInset = 40;
inline constexpr int kStatusBottomOffset = 32;
inline constexpr int kStatusHeight = 24;
inline constexpr int kEditorRightEdgeToleranceDip = 4;
inline constexpr int kEditorCellInsetPx = 1;
inline constexpr int kInlineSaveButtonSize = 26;
inline constexpr int kEditIconSize = 16;
inline constexpr int kEditIconPadding = 4;
inline constexpr int kEditIconStrokeWidth = 1;
} // namespace dict_manager_layout

enum class RowAction { None, Select, Edit, Delete };
enum class DirtyDraftFocusDecision {
    Save,
    KeepDraft,
    Discard
};

void SetDirtyDraftFocusDecisionOverrideForTest(
    std::optional<DirtyDraftFocusDecision> decision) noexcept;
void SetDeleteConfirmationOverrideForTest(
    std::optional<bool> accepted) noexcept;
std::wstring FormatDeleteConfirmationText(
    std::span<const DictRecord> records, UiLanguage language);

struct RowHit {
    int row = -1;
    RowAction action = RowAction::None;
    bool operator==(const RowHit&) const noexcept = default;
};

struct DictListContext {
    std::vector<DictRecordIdentity> selected;
    std::vector<DictRecordIdentity> active_neighbors;
    std::optional<DictRecordIdentity> active;
    std::optional<DictRecordIdentity> top;
    int active_row = -1;
    int top_row = 0;
    int horizontal_scroll = 0;
    bool list_focused = false;
};

struct DictManagerWindow::Impl {
    DictManagerModel model;
    DictEditor editor;
    FluentD2DThemeContext theme;
    ScopedGdiHandle<HFONT> font;
    ScopedImageList row_images;
    ScopedDictListTheme list_item_theme;
    FluentToolWindowViewport viewport;
    ScopedIcon small_icon;
    ScopedIcon big_icon;
    ToolCommandUi command_ui{ReportCommandError, this};
    std::optional<UiLanguage> language_override;
    UiLanguage ui_language = UiLanguage::Auto;
    HINSTANCE instance = nullptr;
    HWND hwnd = nullptr;
    DictManagerWindow* owner = nullptr;
    std::vector<uint64_t> rows;
    std::vector<uint64_t> selected_ids;
    uint64_t selected_id = 0;
    DictFilter filter{};
    std::wstring last_message;
    ToolOperationState operation_state;
    bool ready = false;
    bool updating_layout = false;
    bool updating_rows = false;
    bool updating_filters = false;
    bool updating_editor = false;
    bool ime_composing = false;
    ToolConfigSubscription config_subscription;
    int editing_row = -1;
    ControlId last_editor_focus = ControlId::EditWordInput;
    RowHit pressed_button;

    HWND Child(ControlId id) const noexcept { return GetChildControl(hwnd, id); }
    const wchar_t* Text(const wchar_t* zh, const wchar_t* en) const noexcept {
        return LocalizedUiText(ui_language, zh, en);
    }

    const wchar_t* SourceText(DictEntrySource src) const noexcept {
        switch (src) {
        case DictEntrySource::UserDict:    return Text(L"用户词库", L"User Dict");
        case DictEntrySource::Pinned:      return Text(L"手动置顶", L"Pinned");
        case DictEntrySource::Blocked:     return Text(L"已屏蔽词", L"Blocked");
        case DictEntrySource::PhraseFreq:  return Text(L"词组排序", L"Phrase Ordering");
        case DictEntrySource::PrimaryDict: return Text(L"主词库", L"Primary Dict");
        case DictEntrySource::ExtraDict:   return Text(L"极点扩展词库", L"Jidian Extra Dict");
        default:                           return Text(L"全部来源", L"All Sources");
        }
    }

    static constexpr DictEntrySource SourceFromComboIndex(LRESULT index) noexcept {
        switch (index) {
        case 1: return DictEntrySource::UserDict;
        case 2: return DictEntrySource::Pinned;
        case 3: return DictEntrySource::Blocked;
        case 4: return DictEntrySource::PhraseFreq;
        case 5: return DictEntrySource::PrimaryDict;
        case 6: return DictEntrySource::ExtraDict;
        default: return DictEntrySource::All;
        }
    }

    void UpdateIcons() noexcept;
    void Failure(std::wstring_view operation, ULONG error);
    bool Add(const wchar_t* cls, const wchar_t* text, DWORD style, ControlId id);
    static LRESULT CALLBACK ListProcedure(
        HWND window, UINT message, WPARAM wparam, LPARAM lparam,
        UINT_PTR subclass, DWORD_PTR context) noexcept;
    static LRESULT CALLBACK EditorProcedure(
        HWND window, UINT message, WPARAM wparam, LPARAM lparam,
        UINT_PTR subclass, DWORD_PTR context) noexcept;
    bool CreateControls(DisplayPreferences preferences);
    void UpdateCommands();
    static void ReportCommandError(void*, const char* operation, ULONG error) noexcept;
    ToolCommand UiCommand(ControlId id) const noexcept;
    const wchar_t* CommandText(ControlId id) const noexcept;
    const wchar_t* MenuHeading(size_t index) const noexcept;
    void Layout() noexcept;
    void UpdateTheme() noexcept;
    bool UpdateDisplay(DisplayPreferences preferences, UINT dpi, UiLanguage language) noexcept;
    void RefreshDisplay(const QiQiConfig& config, bool update_language_menu = false);
    void UpdateDisplayTargets() noexcept;
    void ApplyLanguage();
    void UpdateAccessibility() noexcept;
    void UpdateDpi(UINT dpi, const RECT& proposed) noexcept;
    void RecoverDisplay() noexcept;
    void Refilter();
    void ScheduleRefilter();
    DictListContext CaptureListContext() const;
    void SyncSelectionFromList();
    void ToggleRowSelection(int row);
    void SelectAllRows();
    std::array<RECT, 2> RowActionRects(const RECT& cell) const noexcept;
    RowHit HitRowButton(POINT point) const noexcept;
    void CancelRowPress() noexcept;
    void ExecuteRowAction(RowHit hit);
    void RebuildRows();
    void RebuildRows(
        const DictListContext& previous,
        std::optional<DictRecordIdentity> preferred = std::nullopt,
        bool focus_list = false,
        bool reveal_preferred = false);
    void Tick();
    void UpdateStatus();
    std::wstring Cell(const DictRecord& record, int column) const;
    const wchar_t* RowActionText(int row) const noexcept;
    LRESULT Notify(NMHDR& header);
    std::vector<DictRecord> CollectSelectedRecords() const;
    void BeginEdit(int row, int column);
    void BeginNew();
    void CancelEditing(bool focus_list = true);
    void UpdateEditorState(CodeChange change = CodeChange::Automatic);
    void PositionEditor() noexcept;
    void UpdateCommandState() noexcept;
    bool CanExecute(ControlId id) const noexcept;
    [[nodiscard]] const DictRecord* FindOriginal() const noexcept;
    void AutoFillCodeFromWord();
    void ExecuteAddOrUpdate();
    void ExecutePinSelected();
    void ExecuteDeleteSelected();
    void ExecuteDeleteRecords(std::span<const DictRecord> records);
    bool ConfirmDeleteRecords(std::span<const DictRecord> records);
    void ExecutePromoteSelected();
    void ExecuteClearFrequencies();
    void HandleFilterFocus(ControlId target);
    DirtyDraftFocusDecision PromptDirtyDraftFocusDecision();
    void CopySelection();
    void ShowListContextMenu(POINT screen_pt);
    void SelectPrimaryDictDialog();
    void ExecuteRestoreDefaultPrimaryDict();
    void ImportUserDictDialog();
    void ExportSnapshotDialog();
    void BackupBundleDialog();
    void RestoreBundleDialog();
    void Command(int id, int notification);
    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) noexcept;
};

} // namespace qiqi::dict_manager
