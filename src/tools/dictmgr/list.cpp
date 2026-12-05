// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/dictmgr/internal.h"

#include <gsl/gsl>
#include <algorithm>
#include <format>
#include <unordered_map>
#include <utility>
#include <vsstyle.h>

namespace qiqi::dict_manager {
using enum ControlId;
namespace layout = dict_manager_layout;

namespace {
constexpr uint64_t kIdentityHashSeed = 14695981039346656037ull;
constexpr uint64_t kIdentityHashPrime = 1099511628211ull;

constexpr uint64_t HashIdentity(
    DictEntrySource source,
    uint32_t packed_code,
    std::wstring_view word) noexcept {
    uint64_t hash = kIdentityHashSeed;
    const auto combine = [&hash](uint64_t value) noexcept {
        hash ^= value;
        hash *= kIdentityHashPrime;
    };
    combine(std::to_underlying(source));
    combine(packed_code);
    for (const wchar_t character : word) {
        combine(gsl::narrow_cast<uint16_t>(character));
    }
    return hash;
}

constexpr uint64_t HashIdentity(
    const DictRecordIdentity& identity) noexcept {
    return HashIdentity(
        identity.source,
        identity.packed_code,
        identity.word);
}

constexpr uint64_t HashIdentity(
    const DictRecord& record) noexcept {
    return HashIdentity(
        record.source,
        record.packed_code,
        record.word);
}

bool IdentityMatches(
    const DictRecordIdentity& expected,
    const DictRecord* record) noexcept {
    return record != nullptr &&
        expected.source == record->source &&
        expected.packed_code == record->packed_code &&
        expected.word == record->word;
}
} // namespace

void DictManagerWindow::Impl::Refilter() {
    const LRESULT src_sel = ::SendMessageW(Child(SourceCombo), CB_GETCURSEL, 0, 0);
    filter.source = SourceFromComboIndex(src_sel);
    filter.SetQuery(ReadWindowTextString(Child(SearchEdit)));
    RebuildRows();
    UpdateStatus();
}

void DictManagerWindow::Impl::ScheduleRefilter() {
    if (::SetTimer(
            hwnd,
            kSearchFilterTimerId,
            kSearchFilterDelayMs,
            nullptr) != 0) {
        return;
    }
    const DWORD error = ::GetLastError();
    QIQI_LOG_ERROR(
        "DictManager search debounce timer failed (error={})",
        error);
    last_message = std::format(
        L"{} (error={})",
        Text(
            L"搜索合并未能安排，将立即刷新。",
            L"Search debounce could not be scheduled; refreshing now."),
        error);
    Refilter();
    UpdateStatus();
}

DictListContext DictManagerWindow::Impl::CaptureListContext() const {
    DictListContext context;
    const HWND list = Child(List);
    if (!list || !::IsWindow(list)) {
        return context;
    }
    const auto identity_at = [this](int row)
        -> std::optional<DictRecordIdentity> {
        if (row < 0 ||
            gsl::narrow_cast<size_t>(row) >= rows.size()) {
            return std::nullopt;
        }
        const uint64_t id = gsl::at(
            rows,
            gsl::narrow_cast<size_t>(row));
        if (id != 0) {
            if (const auto* record = model.FindById(id)) {
                return IdentityOf(*record);
            }
        } else if (const auto* original = editor.Original()) {
            return IdentityOf(*original);
        }
        return std::nullopt;
    };

    int row = -1;
    while ((row = ListView_GetNextItem(
                list, row, LVNI_SELECTED)) >= 0) {
        if (const auto identity = identity_at(row)) {
            context.selected.push_back(*identity);
        }
    }
    context.active_row = ListView_GetNextItem(
        list,
        -1,
        LVNI_FOCUSED);
    context.active = identity_at(context.active_row);
    if (context.active_row >= 0) {
        for (int distance = 1;
             distance <= 2;
             ++distance) {
            if (const auto after = identity_at(
                    context.active_row + distance)) {
                context.active_neighbors.push_back(*after);
            }
            if (const auto before = identity_at(
                    context.active_row - distance)) {
                context.active_neighbors.push_back(*before);
            }
        }
    }
    context.top_row = ListView_GetTopIndex(list);
    context.top = identity_at(context.top_row);
    context.horizontal_scroll =
        ::GetScrollPos(list, SB_HORZ);
    context.list_focused = ::GetFocus() == list;
    return context;
}

void DictManagerWindow::Impl::RebuildRows() {
    const auto previous = CaptureListContext();
    RebuildRows(previous);
}

void DictManagerWindow::Impl::RebuildRows(
    const DictListContext& previous,
    std::optional<DictRecordIdentity> preferred,
    bool focus_list,
    bool reveal_preferred) {
    CancelRowPress();
    updating_rows = true;
    const auto restore = gsl::finally([this]() noexcept { updating_rows = false; });
    if (reveal_preferred && preferred) {
        const auto* record = model.FindByIdentity(*preferred);
        if (record && !filter.Matches(*record)) {
            updating_filters = true;
            const auto restore_filters =
                gsl::finally([this]() noexcept {
                    updating_filters = false;
                });
            const auto source_index =
                gsl::narrow_cast<int>(
                    std::to_underlying(record->source));
            if (::SendDlgItemMessageW(
                    hwnd,
                    std::to_underlying(SourceCombo),
                    CB_SETCURSEL,
                    source_index,
                    0) == CB_ERR) {
                ReportCommandError(
                    this,
                    "CB_SETCURSEL(reveal saved record)",
                    ERROR_NOT_FOUND);
            }
            if (!::SetDlgItemTextW(
                    hwnd,
                    std::to_underlying(SearchEdit),
                    L"")) {
                ReportCommandError(
                    this,
                    "SetDlgItemTextW(reveal saved record)",
                    ::GetLastError());
            }
            filter.source = record->source;
            filter.SetQuery({});
            last_message += Text(
                L" | 已调整筛选以定位已保存词条",
                L" | Adjusted filter to locate the saved entry");
        }
    }

    std::vector<uint64_t> next;
    next.reserve(model.Records().size());
    for (const auto& rec : model.Records()) {
        if (filter.Matches(rec)) {
            next.push_back(rec.id);
        }
    }
    if (editor.Active()) {
        const auto* original = FindOriginal();
        const auto row = original ? std::ranges::find(next, original->id) : next.end();
        if (row != next.end()) {
            editing_row = gsl::narrow_cast<int>(row - next.begin());
        } else {
            editing_row = std::clamp(editing_row, 0, gsl::narrow_cast<int>(next.size()));
            next.insert(next.begin() + editing_row, 0);
        }
    }

    std::unordered_multimap<uint64_t, size_t> lookup;
    lookup.reserve(next.size());
    const auto identity_at = [this, &next](size_t row)
        -> const DictRecord* {
        const uint64_t id = gsl::at(next, row);
        if (id != 0) return model.FindById(id);
        return editor.Original();
    };
    for (size_t row = 0; row < next.size(); ++row) {
        if (const auto* record = identity_at(row)) {
            lookup.emplace(
                HashIdentity(*record),
                row);
        }
    }
    const auto find_identity = [&](
        const DictRecordIdentity& identity) -> std::optional<int> {
        const auto [first, last] =
            lookup.equal_range(HashIdentity(identity));
        for (auto it = first; it != last; ++it) {
            if (IdentityMatches(
                    identity,
                    identity_at(it->second))) {
                return gsl::narrow_cast<int>(
                    it->second);
            }
        }
        return std::nullopt;
    };

    std::vector<int> selected_rows;
    selected_rows.reserve(previous.selected.size());
    for (const auto& identity : previous.selected) {
        if (const auto row = find_identity(identity);
            row && std::ranges::find(selected_rows, *row) ==
                       selected_rows.end()) {
            selected_rows.push_back(*row);
        }
    }
    std::optional<int> active_row =
        preferred
        ? find_identity(*preferred)
        : std::nullopt;
    if (!active_row && previous.active) {
        active_row = find_identity(*previous.active);
    }
    if (!active_row) {
        for (const auto& identity :
             previous.active_neighbors) {
            active_row = find_identity(identity);
            if (active_row) break;
        }
    }
    if (!active_row &&
        previous.active_row >= 0 &&
        !next.empty()) {
        active_row = std::clamp(
            previous.active_row,
            0,
            gsl::narrow_cast<int>(next.size() - 1));
    }
    if (!active_row && !selected_rows.empty()) {
        active_row = selected_rows.front();
    }
    if (editor.Active()) {
        active_row = editing_row;
    }
    if (active_row) {
        const bool already_selected =
            std::ranges::find(
                selected_rows,
                *active_row) !=
            selected_rows.end();
        if (!already_selected &&
            (preferred ||
             selected_rows.empty() ||
             editor.Active())) {
            selected_rows.push_back(
                *active_row);
        }
    }

    int top_row = std::clamp(
        previous.top_row,
        0,
        std::max(
            0,
            gsl::narrow_cast<int>(next.size()) - 1));
    if (previous.top) {
        top_row = find_identity(*previous.top)
            .value_or(top_row);
    }

    rows.swap(next);
    const HWND list = Child(List);
    ListView_SetItemCountEx(list, gsl::narrow_cast<int>(rows.size()), LVSICF_NOSCROLL);
    ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    for (const int row : selected_rows) {
        ListView_SetItemState(
            list,
            row,
            LVIS_SELECTED,
            LVIS_SELECTED);
    }
    if (active_row) {
        const UINT active_state =
            std::ranges::find(
                selected_rows,
                *active_row) !=
                    selected_rows.end()
            ? LVIS_FOCUSED |
                  LVIS_SELECTED
            : LVIS_FOCUSED;
        ListView_SetItemState(
            list,
            *active_row,
            active_state,
            LVIS_FOCUSED | LVIS_SELECTED);
    }
    auto selection = ReadOwnerDataListSelection(list, rows);
    std::erase(selection.selected_ids, 0);
    selected_ids = std::move(selection.selected_ids);
    selected_id = selection.active_id;
    ::InvalidateRect(list, nullptr, FALSE);
    const int current_horizontal =
        ::GetScrollPos(list, SB_HORZ);
    ListView_Scroll(
        list,
        previous.horizontal_scroll - current_horizontal,
        0);
    if (!rows.empty()) {
        ListView_EnsureVisible(
            list,
            top_row,
            FALSE);
    }
    const int current_top = ListView_GetTopIndex(list);
    if (!rows.empty() &&
        top_row != current_top) {
        RECT row_bounds{};
#pragma warning(suppress : 26477)
        const bool measured = ListView_GetItemRect(
            list,
            top_row,
            &row_bounds,
            LVIR_BOUNDS);
        const int row_height = measured
            ? gsl::narrow_cast<int>(
                std::max(
                    1L,
                    row_bounds.bottom -
                        row_bounds.top))
            : 1;
        const int64_t row_delta =
            gsl::narrow_cast<int64_t>(
                top_row) -
            gsl::narrow_cast<int64_t>(
                current_top);
        const int64_t vertical_offset =
            row_delta *
            gsl::narrow_cast<int64_t>(
                row_height);
        ListView_Scroll(
            list,
            0,
            gsl::narrow<int>(
                vertical_offset));
    }
    if (preferred && active_row) {
        ListView_EnsureVisible(
            list,
            *active_row,
            FALSE);
    } else if (active_row &&
        ListView_GetCountPerPage(list) > 0) {
        ListView_EnsureVisible(
            list,
            *active_row,
            FALSE);
    }
    if ((focus_list || previous.list_focused) &&
        !editor.Active()) {
        ::SetFocus(list);
    }
    PositionEditor();
}

void DictManagerWindow::Impl::SyncSelectionFromList() {
    const HWND list = Child(List);
    auto selection = ReadOwnerDataListSelection(list, rows);
    selected_ids = std::move(selection.selected_ids);
    selected_id = selection.active_id;
    UpdateStatus();
}

void DictManagerWindow::Impl::ToggleRowSelection(int row) {
    if (row < 0 || gsl::narrow_cast<size_t>(row) >= rows.size() || gsl::at(rows, row) == 0) return;
    const HWND list = Child(List);
    const bool selected = (ListView_GetItemState(list, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
    ListView_SetItemState(list, -1, 0, LVIS_FOCUSED);
    ListView_SetItemState(
        list, row, LVIS_FOCUSED | (selected ? 0 : LVIS_SELECTED), LVIS_SELECTED | LVIS_FOCUSED);
    ListView_RedrawItems(list, row, row);
}

std::array<RECT, 2> DictManagerWindow::Impl::RowActionRects(const RECT& cell) const noexcept {
    const int width = gsl::narrow_cast<int>(std::max(2L, cell.right - cell.left));
    const int gap = std::min(theme.ScalePx(layout::kEditIconPadding), std::max(0, width - 2));
    const int size = std::max(1, std::min({FluentControlHeight(theme, layout::kInlineSaveButtonSize),
        (width - gap) / 2, gsl::narrow_cast<int>(cell.bottom - cell.top)}));
    const LONG left = cell.left + (width - 2 * size - gap) / 2;
    const LONG top = cell.top + (cell.bottom - cell.top - size) / 2;
    return {RECT{left, top, left + size, top + size},
        RECT{left + size + gap, top, left + 2 * size + gap, top + size}};
}

RowHit DictManagerWindow::Impl::HitRowButton(POINT point) const noexcept {
    LVHITTESTINFO hit{};
    hit.pt = point;
    const HWND list = Child(List);
    const int row = ListView_SubItemHitTest(list, &hit);
    if (row < 0 || gsl::narrow_cast<size_t>(row) >= rows.size()) return {};
    if (hit.iSubItem == std::to_underlying(ColumnId::Select)) {
        return gsl::at(rows, row) == 0 ? RowHit{} : RowHit{row, RowAction::Select};
    }
    if (hit.iSubItem != std::to_underlying(ColumnId::Action)) return {};
    RECT cell{};
#pragma warning(suppress : 26477) // ListView_GetSubItemRect expands to a null-pointer check.
    if (!ListView_GetSubItemRect(list, row, hit.iSubItem, LVIR_BOUNDS, &cell)) return {};
    const auto buttons = RowActionRects(cell);
    if (::PtInRect(&buttons.front(), point) && !(editor.Active() && row == editing_row)) {
        return {row, RowAction::Edit};
    }
    if (::PtInRect(&buttons.back(), point) && gsl::at(rows, row) != 0) return {row, RowAction::Delete};
    return {};
}

void DictManagerWindow::Impl::CancelRowPress() noexcept {
    pressed_button = {};
    if (::GetCapture() == Child(List) && !::ReleaseCapture()) {
        ReportCommandError(this, "ReleaseCapture(row button)", ::GetLastError());
    }
}

void DictManagerWindow::Impl::ExecuteRowAction(RowHit hit) {
    if (hit.action == RowAction::Select) {
        ToggleRowSelection(hit.row);
    } else if (hit.action == RowAction::Edit) {
        BeginEdit(hit.row, std::to_underlying(ColumnId::Code));
    } else if (hit.action == RowAction::Delete) {
        if (!editor.CanExecute(EditorCommand::ChangeRecords)) {
            last_message = Text(L"请先保存当前编辑，或按 Esc 取消。",
                L"Save the current edit or press Esc to cancel first.");
            UpdateStatus();
            return;
        }
        const auto* record = model.FindById(gsl::at(rows, hit.row));
        if (record) {
            const std::array selected{*record};
            ExecuteDeleteRecords(selected);
        }
    }
}

void DictManagerWindow::Impl::SelectAllRows() {
    const HWND list = Child(List);
    if (rows.empty()) return;
    {
        updating_rows = true;
        const auto restore = gsl::finally([this]() noexcept { updating_rows = false; });
        ListView_SetItemState(list, -1, LVIS_SELECTED, LVIS_SELECTED);
    }
    SyncSelectionFromList();
}

const DictRecord* DictManagerWindow::Impl::FindOriginal() const noexcept {
    return editor.FindOriginal(model.Records());
}

void DictManagerWindow::Impl::BeginEdit(int row, int column) {
    if (editor.Active() && row == editing_row) {
        ListView_EnsureVisible(Child(List), editing_row, FALSE);
        PositionEditor();
        ::SetFocus(Child(column == std::to_underlying(ColumnId::Code) ? EditCodeInput : EditWordInput));
        return;
    }
    if (row < 0 || gsl::narrow_cast<size_t>(row) >= rows.size()) return;
    const auto* record = model.FindById(gsl::at(rows, gsl::narrow_cast<size_t>(row)));
    if (!record) return;
    ListView_SetItemState(Child(List), -1, 0, LVIS_FOCUSED);
    ListView_SetItemState(Child(List), row, LVIS_FOCUSED, LVIS_FOCUSED);
    const bool discard_new = editor.Mode() == EditorMode::NewDraft;
    const int previous_row = editing_row;
    editor.BeginExisting(*record);
    editing_row = row;
    ime_composing = false;
    if (discard_new) {
        RebuildRows();
    } else if (previous_row >= 0) {
        ListView_RedrawItems(Child(List), previous_row, previous_row);
    }
    updating_editor = true;
    const auto restore = gsl::finally([this]() noexcept { updating_editor = false; });
    ::SetWindowTextW(Child(EditWordInput), record->word.c_str());
    ::SetWindowTextW(Child(EditCodeInput), record->code.c_str());
    UpdateCommandState();
    ListView_EnsureVisible(Child(List), editing_row, FALSE);
    PositionEditor();
    const HWND input = Child(column == std::to_underlying(ColumnId::Code) ? EditCodeInput : EditWordInput);
    ::SetFocus(input);
    ::SendMessageW(input, EM_SETSEL, 0, -1);
    last_message = record->source == DictEntrySource::UserDict
        ? Text(L"行内编辑：Enter 保存，Esc 取消。", L"Inline edit: Enter to save, Esc to cancel.")
        : Text(L"行内编辑：另存为用户词条；Enter 保存，Esc 取消。", L"Inline edit: save as a user word; Enter to save, Esc to cancel.");
    UpdateStatus();
}

void DictManagerWindow::Impl::BeginNew() {
    if (editor.Active()) {
        BeginEdit(editing_row, std::to_underlying(ColumnId::Word));
        return;
    }
    if (!editor.BeginNew()) return;
    editing_row = 0;
    {
        updating_editor = true;
        const auto restore = gsl::finally([this]() noexcept { updating_editor = false; });
        ::SetWindowTextW(Child(EditWordInput), L"");
        ::SetWindowTextW(Child(EditCodeInput), L"");
    }
    RebuildRows();
    UpdateCommandState();
    ListView_EnsureVisible(Child(List), editing_row, FALSE);
    PositionEditor();
    ::SetFocus(Child(EditWordInput));
    last_message = Text(L"新增词条：输入词条可自动取码；Enter 保存，Esc 取消。",
        L"New word: type a word for auto code; Enter to save, Esc to cancel.");
    UpdateStatus();
}

void DictManagerWindow::Impl::CancelEditing(bool focus_list) {
    if (!editor.Active()) return;
    const auto previous = CaptureListContext();
    std::optional<DictRecordIdentity> original;
    if (editor.Original()) {
        original = IdentityOf(
            *editor.Original());
    }
    editor.Cancel();
    editing_row = -1;
    ime_composing = false;
    RebuildRows(
        previous,
        original,
        focus_list);
    UpdateCommandState();
    last_message = Text(L"已取消编辑，未保存更改。", L"Edit cancelled; no changes saved.");
    UpdateStatus();
    Tick();
}

void DictManagerWindow::Impl::Tick() {
    RefreshDisplay(LoadConfig());
    if (editor.Active()) return;
    const auto previous = CaptureListContext();
    if (model.PollExternalChanges()) {
        RebuildRows(previous);
        UpdateStatus();
    }
}

namespace {

std::wstring_view OperationText(
    std::string_view operation,
    UiLanguage language) noexcept {
    const bool english =
        ResolveUiLanguage(language) ==
        UiLanguage::EnUs;
    if (operation == "dictionary.save") {
        return english ? L"Save entry" : L"保存词条";
    }
    if (operation == "dictionary.reload") {
        return english ? L"Reload dictionaries" : L"重载词库";
    }
    if (operation == "dictionary.delete") {
        return english ? L"Change records" : L"更改记录";
    }
    if (operation == "dictionary.import") {
        return english ? L"Import entries" : L"导入词条";
    }
    if (operation == "dictionary.export") {
        return english ? L"Export entries" : L"导出词条";
    }
    if (operation == "dictionary.backup") {
        return english ? L"Create backup" : L"创建备份";
    }
    if (operation == "dictionary.restore") {
        return english ? L"Restore backup" : L"恢复备份";
    }
    if (operation == "dictionary.pin") {
        return english ? L"Pinning" : L"置顶操作";
    }
    if (operation == "dictionary.promote") {
        return english ? L"Phrase ordering" : L"词组排序";
    }
    if (operation == "dictionary.copy") {
        return english ? L"Copy entries" : L"复制词条";
    }
    if (operation ==
        "dictionary.primary") {
        return english
            ? L"Primary dictionary"
            : L"主词库操作";
    }
    return english
        ? L"Dictionary operation"
        : L"词库操作";
}

} // namespace

void DictManagerWindow::Impl::UpdateStatus() {
    auto status = std::format(
        L"{}: {} / {} | {}: {} | {}: {} | {}: {} | {}: {} | {}: {}",
        Text(L"当前显示", L"Visible"),
        rows.size() - (editor.Active() && std::ranges::find(rows, uint64_t{0}) != rows.end() ? 1 : 0),
        model.Records().size(),
        Text(L"用户词", L"User"),
        model.UserEntryCount(),
        Text(L"置顶", L"Pinned"),
        model.PinnedEntryCount(),
        Text(L"已屏蔽", L"Blocked"),
        model.BlockedEntryCount(),
        Text(L"词组排序", L"Phrase ordering"),
        model.PhraseFreqCount(),
        Text(L"系统词库", L"System dict"),
        model.SystemEntryCount());
    if (model.ActivePrimaryDict() == PrimaryDict::Custom && !model.ActivePrimaryDictPath().empty()) {
        status += std::format(
            L" | {}: {}",
            Text(L"替换系统主词库", L"Replacement system dict"),
            model.ActivePrimaryDictPath().filename().wstring());
    }
    if (!last_message.empty()) {
        status = last_message + L" | " + status;
    }
    const auto& operation =
        operation_state.Outcome();
    if (operation.status !=
        ToolOperationStatus::Idle) {
        const auto operation_text =
            FormatToolOperationStatus(
                OperationText(
                    operation.operation,
                    ui_language),
                operation,
                ui_language);
        if (!operation_text.empty()) {
            status =
                operation_text +
                L" | " +
                status;
        }
    }
    if (editor.Dirty()) {
        status = std::wstring(Text(L"* 未保存的更改", L"* Unsaved changes")) + L" | " + status;
    }
    status += std::format(L" | {}: {}", Text(L"已选择", L"Selected"), selected_ids.size());
    ::SetWindowTextW(Child(Status), status.c_str());
}

std::wstring DictManagerWindow::Impl::Cell(const DictRecord& record, int column) const {
    switch (gsl::narrow_cast<ColumnId>(column)) {
    case ColumnId::Code: return record.code;
    case ColumnId::Word: return record.word;
    case ColumnId::Source: return SourceText(record.source);
    case ColumnId::Rank: return std::to_wstring(record.rank_in_code);
    default: return {};
    }
}

const wchar_t* DictManagerWindow::Impl::RowActionText(int row) const noexcept {
    if (editor.Active() && row == editing_row) {
        return Text(
            L"保存（Enter）；取消编辑（Esc）",
            L"Save (Enter); Cancel edit (Escape)");
    }
    return Text(
        L"编辑（F2 或 Enter）；删除 / 屏蔽 / 恢复（Delete）",
        L"Edit (F2 or Enter); Delete / Block / Restore (Delete)");
}

LRESULT DictManagerWindow::Impl::Notify(NMHDR& header) {
    if (header.idFrom != gsl::narrow_cast<UINT_PTR>(std::to_underlying(List))) return 0;
    if (header.code == NM_CUSTOMDRAW) {
        auto& draw = *reinterpret_cast<NMLVCUSTOMDRAW*>(&header);
        if (draw.nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (draw.nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYSUBITEMDRAW;
        if (draw.iSubItem == std::to_underlying(ColumnId::Action)) {
            if (draw.nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
                const bool selected =
                    (ListView_GetItemState(
                         Child(List),
                         gsl::narrow_cast<int>(
                             draw.nmcd.dwItemSpec),
                         LVIS_SELECTED) &
                     LVIS_SELECTED) != 0;
                const bool list_active =
                    ::GetFocus() ==
                        Child(List) &&
                    ::GetForegroundWindow() ==
                        hwnd;
                const int state =
                    !selected
                        ? LISS_NORMAL
                        : list_active
                            ? LISS_SELECTED
                            : LISS_SELECTEDNOTFOCUS;
                HRESULT painted =
                    E_NOTIMPL;
                if (!theme.appearance
                         .system_high_contrast &&
                    list_item_theme) {
                    painted =
                        ::DrawThemeBackground(
                            list_item_theme.Get(),
                            draw.nmcd.hdc,
                            LVP_LISTITEM,
                            state,
                            &draw.nmcd.rc,
                            nullptr);
                }
                if (FAILED(painted)) {
                    const COLORREF background =
                        IsHighContrastEnabled()
                            ? ::GetSysColor(
                                selected
                                    ? COLOR_HIGHLIGHT
                                    : COLOR_WINDOW)
                            : selected
                                ? (list_active
                                       ? theme
                                             .appearance
                                             .palette
                                             .hover_bg
                                       : theme
                                                 .appearance
                                                 .palette
                                                 .is_dark
                                           ? theme
                                                 .appearance
                                                 .palette
                                                 .surface_bg
                                           : RGB(
                                                 217,
                                                 217,
                                                 217))
                                : theme
                                      .appearance
                                      .palette
                                      .input_bg;
                    const ScopedGdiHandle<
                        HBRUSH>
                        brush(
                            ::CreateSolidBrush(
                                background));
                    if (!brush ||
                        !::FillRect(
                            draw.nmcd.hdc,
                            &draw.nmcd.rc,
                            brush.Get())) {
                        ReportCommandError(
                            this,
                            "FillRect(action background)",
                            ::GetLastError());
                        return CDRF_DODEFAULT;
                    }
                }
                return CDRF_NOTIFYPOSTPAINT |
                    CDRF_SKIPDEFAULT;
            }
            if (draw.nmcd.dwDrawStage == (CDDS_ITEMPOSTPAINT | CDDS_SUBITEM)) {
                RECT cell{};
                const HWND list = Child(List);
                const int row = gsl::narrow_cast<int>(draw.nmcd.dwItemSpec);
                cell.left = draw.iSubItem;
                cell.top = LVIR_BOUNDS;
                if (!::SendMessageW(
                        list,
                        LVM_GETSUBITEMRECT,
                        gsl::narrow_cast<WPARAM>(row),
                        reinterpret_cast<LPARAM>(&cell))) {
                    ReportCommandError(this, "ListView_GetSubItemRect(row buttons)", ERROR_NOT_FOUND);
                    return CDRF_DODEFAULT;
                }
                const ScopedSaveDC saved(draw.nmcd.hdc);
                if (!saved) {
                    ReportCommandError(this, "SaveDC(edit icon)", ::GetLastError());
                    return CDRF_DODEFAULT;
                }
                const int clipped = ::IntersectClipRect(draw.nmcd.hdc, cell.left, cell.top, cell.right, cell.bottom);
                if (clipped == ERROR) {
                    ReportCommandError(this, "IntersectClipRect(edit icon)", ::GetLastError());
                    return CDRF_DODEFAULT;
                }
                if (clipped == NULLREGION) return CDRF_DODEFAULT;
                const auto buttons = RowActionRects(cell);
                const int size = std::max(1, std::min({theme.ScalePx(layout::kEditIconSize),
                    gsl::narrow_cast<int>(buttons.front().right - buttons.front().left),
                    gsl::narrow_cast<int>(buttons.front().bottom - buttons.front().top)}));
                const int stroke = std::max(1, theme.ScalePx(layout::kEditIconStrokeWidth));
                const bool selected =
                    (ListView_GetItemState(
                         list,
                         row,
                         LVIS_SELECTED) &
                     LVIS_SELECTED) != 0;
                const COLORREF foreground =
                    IsHighContrastEnabled()
                    ? ::GetSysColor(
                        selected
                        ? COLOR_HIGHLIGHTTEXT
                        : COLOR_WINDOWTEXT)
                    : theme.appearance.palette
                        .text_primary;
                if (!(editor.Active() && row == editing_row)) {
                    command_ui.DrawIcon(
                        draw.nmcd.hdc, buttons.front(), ToolIcon::Edit, size, stroke, foreground);
                }
                if (row >= 0 && gsl::narrow_cast<size_t>(row) < rows.size() && gsl::at(rows, row) != 0) {
                    command_ui.DrawIcon(draw.nmcd.hdc, buttons.back(), ToolIcon::Delete, size, stroke,
                        editor.Active() ? DisabledControlText(theme) : foreground);
                }
            }
        }
        return CDRF_DODEFAULT;
    } else if (header.code == LVN_GETINFOTIPW) {
        auto& info = *reinterpret_cast<NMLVGETINFOTIPW*>(&header);
        if (info.iSubItem == std::to_underlying(ColumnId::Action) && info.pszText && info.cchTextMax > 0) {
            wcsncpy_s(info.pszText, gsl::narrow_cast<size_t>(info.cchTextMax),
                RowActionText(info.iItem), _TRUNCATE);
        }
    } else if (header.code == LVN_GETDISPINFOW) {
        auto& info = *reinterpret_cast<NMLVDISPINFOW*>(&header);
        if ((info.item.mask & LVIF_STATE) && info.item.iItem >= 0 &&
            gsl::narrow_cast<size_t>(info.item.iItem) < rows.size()) {
            // Virtual lists do not store checkbox state; selection is the single source of truth.
            const bool selected =
                (ListView_GetItemState(Child(List), info.item.iItem, LVIS_SELECTED) & LVIS_SELECTED) != 0;
            info.item.stateMask |= LVIS_STATEIMAGEMASK;
            info.item.state = (info.item.state & ~LVIS_STATEIMAGEMASK) |
                (gsl::at(rows, info.item.iItem) == 0 ? 0 : INDEXTOSTATEIMAGEMASK(selected ? 2 : 1));
        }
        if ((info.item.mask & LVIF_TEXT) && info.item.iItem >= 0 &&
            gsl::narrow_cast<size_t>(info.item.iItem) < rows.size()) {
            const auto id = gsl::at(rows, gsl::narrow_cast<size_t>(info.item.iItem));
            const auto* rec = id == 0 && editor.Original() ? editor.Original() : model.FindById(id);
            {
                auto text = info.item.iSubItem ==
                        std::to_underlying(
                            ColumnId::Action)
                    ? std::wstring(
                        RowActionText(
                            info.item.iItem))
                    : rec ? Cell(*rec, info.item.iSubItem)
                    : (info.item.iSubItem == std::to_underlying(ColumnId::Source)
                        ? Text(L"新增用户词", L"New User Word") : L"");
                if (editor.Dirty() && info.item.iItem == editing_row &&
                    info.item.iSubItem == std::to_underlying(ColumnId::Source)) {
                    text.insert(0, L"* ");
                }
                if (info.item.pszText && info.item.cchTextMax > 0) {
                    wcsncpy_s(
                        info.item.pszText,
                        gsl::narrow_cast<size_t>(info.item.cchTextMax),
                        text.c_str(),
                        _TRUNCATE);
                }
            }
        }
    } else if (header.code == LVN_ITEMCHANGED && !updating_rows) {
        const auto& change = *reinterpret_cast<const NMLISTVIEW*>(&header);
        if ((change.uChanged & LVIF_STATE) &&
            ((change.uOldState ^ change.uNewState) & (LVIS_SELECTED | LVIS_FOCUSED))) {
            SyncSelectionFromList();
        }
    } else if (header.code == LVN_ODSTATECHANGED && !updating_rows) {
        SyncSelectionFromList();
    } else if (header.code == NM_DBLCLK) {
        const auto& click = *reinterpret_cast<const NMITEMACTIVATE*>(&header);
        LVHITTESTINFO hit{};
        hit.pt = click.ptAction;
        const int row = ListView_SubItemHitTest(Child(List), &hit);
        if (row >= 0) {
            if (hit.iSubItem == std::to_underlying(ColumnId::Code) ||
                hit.iSubItem == std::to_underlying(ColumnId::Word)) {
                BeginEdit(row, hit.iSubItem);
            }
        }
    } else if (header.code == LVN_ENDSCROLL) {
        PositionEditor();
    }
    return 0;
}

std::vector<DictRecord> DictManagerWindow::Impl::CollectSelectedRecords() const {
    std::vector<DictRecord> result;
    const HWND list = Child(List);
    int index = -1;
    while ((index = ListView_GetNextItem(list, index, LVNI_SELECTED)) >= 0) {
        if (gsl::narrow_cast<size_t>(index) < rows.size()) {
            if (const auto* rec = model.FindById(gsl::at(rows, gsl::narrow_cast<size_t>(index)))) {
                result.push_back(*rec);
            }
        }
    }
    if (result.empty() && selected_id != 0) {
        if (const auto* rec = model.FindById(selected_id)) {
            result.push_back(*rec);
        }
    }
    return result;
}

} // namespace qiqi::dict_manager
