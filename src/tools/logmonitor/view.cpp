// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/logmonitor/internal.h"
#include "common/ui/window.h"
#include "common/ui/uiutil.h"

#include <gsl/gsl>
#include <algorithm>
#include <format>
#include <system_error>

namespace qiqi::monitor {
using enum ControlId;

namespace {

size_t TraceDepth(
    const Event& event,
    const EventBuffer& buffer) noexcept {
    if (event.related_activity_id ==
        GUID_NULL) {
        return 0;
    }
    size_t depth = 0;
    GUID parent =
        event.related_activity_id;
    uint64_t before = event.id;
    const auto& events =
        buffer.Events();
    for (; depth < 8; ++depth) {
        const auto found =
            std::find_if(
                events.rbegin(),
                events.rend(),
                [=](const Event& candidate) noexcept {
                    return candidate.id !=
                               before &&
                        candidate
                            .activity_id ==
                            parent;
                });
        if (found == events.rend() ||
            found
                    ->related_activity_id ==
                GUID_NULL) {
            return found == events.rend()
                ? depth
                : depth + 1;
        }
        parent =
            found
                ->related_activity_id;
        before = found->id;
    }
    return depth;
}

} // namespace

void MonitorWindow::Impl::RefreshProcessChoices(bool force) {
    if (!force && (::SendMessageW(Child(Process), CB_GETDROPPEDSTATE, 0, 0) ||
                   ::SendMessageW(Child(Pid), CB_GETDROPPEDSTATE, 0, 0))) {
        process_choices_pending = true;
        return;
    }
    updating_filters = true;
    const auto restore = gsl::finally([this]() noexcept { updating_filters = false; });
    auto next = CollectProcessChoices(Current(), filter.process);
    PrependAllProcessChoice(
        next,
        AllProcessesText());
    const auto replace = [&](ControlId id, const std::vector<std::wstring>& items) {
        std::vector<const wchar_t*> text;
        text.reserve(items.size());
        for (const auto& item : items) text.push_back(item.c_str());
        const HRESULT hr = ReplaceComboBoxItems(Child(id), text);
        if (FAILED(hr)) throw std::system_error(gsl::narrow_cast<int>(hr),
            std::system_category(), "RefreshProcessChoices::ReplaceComboBoxItems");
    };
    if (next.names != process_choices.names) {
        const LRESULT edit_selection = ::SendMessageW(Child(Process), CB_GETEDITSEL, 0, 0);
        replace(Process, next.names);
        if (filter.process.empty()) {
            SetProcessText(AllProcessesText());
        } else {
            if (!::SetWindowTextW(Child(Process), filter.process.c_str())) {
                diagnostics.Record(
                    2, L"Set process filter edit text", ::GetLastError());
            }
            if (::SendMessageW(
                    Child(Process), CB_SETEDITSEL, 0, edit_selection) == CB_ERR) {
                diagnostics.Record(
                    2, L"Restore process filter edit selection",
                    gsl::narrow_cast<ULONG>(CB_ERR));
            }
        }
    } else if (
        filter.process.empty() &&
        !IsAllProcessesText(
            ReadWindowTextString(
                Child(Process)))) {
        SetProcessText(AllProcessesText());
    }
    const bool single = !filter.process.empty() && next.pids.size() == 1;
    const bool was_single = automatic_pid;
    if (single) {
        filter.pid = next.pids.front();
    } else if (automatic_pid || (filter.pid &&
               std::find(next.pids.begin(), next.pids.end(), *filter.pid) == next.pids.end())) {
        filter.pid.reset();
    }
    automatic_pid = single;
    if (force || next.pids != process_choices.pids || single != was_single) {
        std::vector<std::wstring> pids;
        if (!single) pids.emplace_back(Text(L"全部", L"All"));
        for (const DWORD pid : next.pids) pids.push_back(std::to_wstring(pid));
        replace(Pid, pids);
    }
    int selected_pid = 0;
    if (filter.pid && !single) {
        const auto found = std::find(next.pids.begin(), next.pids.end(), *filter.pid);
        if (found != next.pids.end()) selected_pid = gsl::narrow_cast<int>(found - next.pids.begin()) + 1;
    }
    ::SendMessageW(Child(Pid), CB_SETCURSEL, gsl::narrow_cast<WPARAM>(selected_pid), 0);
    ::EnableWindow(Child(Pid), !single && !next.pids.empty());
    process_choices = std::move(next);
    process_choices_pending = false;
}

void MonitorWindow::Impl::SetProcessText(const wchar_t* text) noexcept {
    const HWND combo = Child(Process);
    if (!::SetWindowTextW(combo, text)) {
        diagnostics.Record(2, L"Set process filter text", ::GetLastError());
        return;
    }
    COMBOBOXINFO info{};
    info.cbSize = sizeof(info);
    if (!::GetComboBoxInfo(combo, &info) || !info.hwndItem) {
        diagnostics.Record(2, L"Read process filter edit control", ::GetLastError());
        return;
    }
    const int caret = ::GetWindowTextLengthW(info.hwndItem);
    ::SendMessageW(
        info.hwndItem, EM_SETSEL,
        gsl::narrow_cast<WPARAM>(caret),
        gsl::narrow_cast<LPARAM>(caret));
}

void MonitorWindow::Impl::Refilter() {
    const auto process = ReadWindowTextString(Child(Process));
    const std::wstring normalized =
        IsAllProcessesText(process)
            ? std::wstring{}
            : process;
    if (normalized != filter.process) {
        filter.process = normalized;
        filter.pid.reset();
        automatic_pid = false;
    }
    RefreshProcessChoices();
    const LRESULT level = ::SendMessageW(Child(Level), CB_GETCURSEL, 0, 0);
    filter.level = level >= 0 ? gsl::narrow_cast<UCHAR>(level) : 0;
    const LRESULT category = ::SendMessageW(Child(Category), CB_GETCURSEL, 0, 0);
    filter.keyword = CategoryMaskFromIndex(category);
    filter.text = ReadWindowTextString(Child(Search));
    RebuildRows();
}

size_t MonitorWindow::Impl::NewVisibleEventCount() const noexcept {
    if (!paused) return 0;
    const auto first_new =
        std::upper_bound(
            rows.begin(),
            rows.end(),
            follow_watermark);
    return gsl::narrow_cast<size_t>(
        rows.end() - first_new);
}

bool MonitorWindow::Impl::IsListAtLatest(
    HWND list) const noexcept {
    const int count =
        ListView_GetItemCount(list);
    if (count <= 0) return true;
    const int top =
        ListView_GetTopIndex(list);
    const int page =
        std::max(
            1,
            ListView_GetCountPerPage(list));
    return top + page >= count;
}

void MonitorWindow::Impl::SuspendAutoFollow() {
    if (paused) return;
    paused = true;
    follow_watermark =
        rows.empty()
        ? 0
        : rows.back();
    RefreshCommandState();
    UpdateStatus();
}

void MonitorWindow::Impl::FollowLatest() {
    paused = false;
    follow_watermark = 0;
    if (!metrics_view && !rows.empty()) {
        ListView_EnsureVisible(
            Child(List),
            gsl::narrow_cast<int>(
                rows.size() - 1),
            FALSE);
        ::InvalidateRect(
            Child(List),
            nullptr,
            FALSE);
    }
    RefreshCommandState();
    UpdateStatus();
}

void MonitorWindow::Impl::ObserveListScroll(
    HWND list) {
    if (metrics_view ||
        paused ||
        IsListAtLatest(list)) {
        return;
    }
    SuspendAutoFollow();
}

void MonitorWindow::Impl::SyncSelectionFromList() {
    const HWND list = Child(List);
    auto selection = ReadOwnerDataListSelection(list, rows);
    selected_ids = std::move(selection.selected_ids);
    selected = selection.active_id;
    if (!selected_ids.empty() &&
        !metrics_view) {
        SuspendAutoFollow();
    }
    UpdateDetails();
    RefreshCommandState();
}

const Event* MonitorWindow::Impl::FirstSelectedEvent() const noexcept {
    const int row = ListView_GetNextItem(Child(List), -1, LVNI_SELECTED);
    if (row >= 0 && gsl::narrow_cast<size_t>(row) < rows.size()) {
        return Current().Find(gsl::at(rows, gsl::narrow_cast<size_t>(row)));
    }
    return Current().Find(selected);
}

void MonitorWindow::Impl::SelectAllRows() {
    if (metrics_view) {
        diagnostics.Record(3, L"Metrics view uses single dimension selection", ERROR_NOT_SUPPORTED);
        return;
    }
    const HWND list = Child(List);
    if (rows.empty()) return;
    {
        updating_rows = true;
        const auto restore = gsl::finally([this]() noexcept { updating_rows = false; });
        ListView_SetItemState(list, -1, LVIS_SELECTED, LVIS_SELECTED);
    }
    SyncSelectionFromList();
}

void MonitorWindow::Impl::RebuildRows() {
    std::vector<uint64_t> next;
    next.reserve(Current().Events().size());
    for (const auto& event : Current().Events()) {
        if (filter.Matches(event)) next.push_back(event.id);
    }
    ApplyRows(std::move(next));
    follow_watermark =
        rows.empty()
        ? 0
        : rows.back();
}

void MonitorWindow::Impl::AppendRows(
    std::span<const uint64_t> added_ids) {
    if (!Current().Events().empty()) {
        std::vector<uint64_t> next = rows;
        const uint64_t oldest =
            Current().Events().front().id;
        const auto expired =
            std::ranges::lower_bound(
                next,
                oldest);
        next.erase(next.begin(), expired);
        next.insert(
            next.end(),
            added_ids.begin(),
            added_ids.end());
        ApplyRows(std::move(next));
        return;
    }
    ApplyRows({});
}

void MonitorWindow::Impl::ApplyRows(
    std::vector<uint64_t> next) {
    const HWND list = Child(List);
    const auto previous_selected =
        selected_ids;
    const uint64_t previous_active =
        selected;
    const int old_top =
        ListView_GetTopIndex(list);
    std::optional<uint64_t> top_id;
    if (old_top >= 0 &&
        gsl::narrow_cast<size_t>(old_top) <
            rows.size()) {
        top_id = gsl::at(
            rows,
            gsl::narrow_cast<size_t>(
                old_top));
    }
    const int old_focus =
        ListView_GetNextItem(
            list,
            -1,
            LVNI_FOCUSED);
    std::optional<uint64_t> focus_id;
    if (old_focus >= 0 &&
        gsl::narrow_cast<size_t>(old_focus) <
            rows.size()) {
        focus_id = gsl::at(
            rows,
            gsl::narrow_cast<size_t>(
                old_focus));
    }
    const bool had_list_focus =
        ::GetFocus() == list;

    rows.swap(next);
    updating_rows = true;
    const auto restore =
        gsl::finally([this]() noexcept {
            updating_rows = false;
        });
    ListView_SetItemCountEx(list, gsl::narrow_cast<int>(rows.size()), LVSICF_NOSCROLL);
    ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);

    std::vector<uint64_t> retained =
        previous_selected;
    std::erase_if(
        retained,
        [this](uint64_t id) {
            return !std::ranges::binary_search(
                rows,
                id);
        });
    for (const uint64_t id : retained) {
        const auto row =
            std::ranges::lower_bound(
                rows,
                id);
        if (row != rows.end() &&
            *row == id) {
            ListView_SetItemState(
                list,
                gsl::narrow_cast<int>(
                    row - rows.begin()),
                LVIS_SELECTED,
                LVIS_SELECTED);
        }
    }
    selected_ids.swap(retained);
    const auto row_for_id = [this](
        uint64_t id)
        -> std::optional<int> {
        if (id == 0) {
            return std::nullopt;
        }
        const auto row =
            std::ranges::lower_bound(
                rows,
                id);
        return row != rows.end() &&
                       *row == id
            ? std::optional{
                  gsl::narrow_cast<int>(
                      row - rows.begin())}
            : std::nullopt;
    };
    const auto active =
        row_for_id(previous_active);
    const auto focus = focus_id
        ? row_for_id(*focus_id)
        : std::nullopt;
    const auto selected_row =
        active
        ? active
        : focus_id
            ? focus
            : std::nullopt;
    if (selected_row) {
        selected =
            gsl::at(
                rows,
                gsl::narrow_cast<size_t>(
                    *selected_row));
        ListView_SetItemState(
            list,
            *selected_row,
            LVIS_FOCUSED,
            LVIS_FOCUSED);
    } else if (!selected_ids.empty()) {
        const auto row =
            std::ranges::lower_bound(
                rows,
                selected_ids.front());
        selected = selected_ids.front();
        ListView_SetItemState(
            list,
            gsl::narrow_cast<int>(
                row - rows.begin()),
            LVIS_FOCUSED,
            LVIS_FOCUSED);
    } else {
        selected = 0;
    }

    if (!paused && !rows.empty()) {
        ListView_EnsureVisible(
            list,
            gsl::narrow_cast<int>(
                rows.size() - 1),
            FALSE);
    } else if (!rows.empty()) {
        int restored_top =
            std::clamp(
                old_top,
                0,
                gsl::narrow_cast<int>(
                    rows.size() - 1));
        if (top_id) {
            const auto row =
                std::ranges::lower_bound(
                    rows,
                    *top_id);
            if (row != rows.end() &&
                *row == *top_id) {
                restored_top =
                    gsl::narrow_cast<int>(
                        row - rows.begin());
            }
        }
        ListView_EnsureVisible(
            list,
            restored_top,
            FALSE);
        const int current_top =
            ListView_GetTopIndex(list);
        if (current_top !=
            restored_top) {
            RECT bounds{};
#pragma warning(suppress : 26477)
            const bool measured =
                ListView_GetItemRect(
                    list,
                    restored_top,
                    &bounds,
                    LVIR_BOUNDS);
            const int row_height =
                measured
                ? gsl::narrow_cast<int>(
                      std::max(
                          1L,
                          bounds.bottom -
                              bounds.top))
                : 1;
            const int64_t row_delta =
                gsl::narrow_cast<int64_t>(
                    restored_top) -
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
    }
    if (had_list_focus &&
        ::IsWindow(list)) {
        ::SetFocus(list);
    }
    if (previous_selected !=
            selected_ids ||
        previous_active != selected) {
        UpdateDetails();
    }
    ::InvalidateRect(list, nullptr, FALSE);
}

void MonitorWindow::Impl::Tick() {
    RefreshDisplay();
    std::vector<uint64_t> added_log_rows;
    std::vector<uint64_t> added_diagnostic_rows;
    added_log_rows.reserve(
        kMonitorEventConsumeBudget);
    added_diagnostic_rows.reserve(
        kMonitorDiagnosticConsumeBudget);
    bool log_buffer_changed = false;
    bool diagnostic_buffer_changed = false;
    for (auto& event :
         pending.Take(
             kMonitorEventConsumeBudget)) {
        if (!events.Push(
                std::move(event))) {
            continue;
        }
        log_buffer_changed = true;
        const auto& stored =
            events.Events().back();
        if (!diagnostic_view &&
            filter.Matches(stored)) {
            added_log_rows.push_back(
                stored.id);
        }
    }
    DrainMetrics(collector.metric_queue, metrics, diagnostics, ::GetTickCount64());
    for (auto& event :
         diagnostics.queue.Take(
             kMonitorDiagnosticConsumeBudget)) {
        if (event.level <= 2) last_error = event.message.substr(0, 512);
        if (!tools.Push(
                std::move(event))) {
            continue;
        }
        diagnostic_buffer_changed = true;
        const auto& stored =
            tools.Events().back();
        if (diagnostic_view &&
            filter.Matches(stored)) {
            added_diagnostic_rows.push_back(
                stored.id);
        }
    }
    ++ticks;
    const bool refresh_choices =
        ticks % kMonitorLossPollTicks == 0;
    if (refresh_choices) {
        collector.PollLoss();
    }
    if (!diagnostic_view &&
        log_buffer_changed) {
        AppendRows(added_log_rows);
    } else if (diagnostic_view &&
        diagnostic_buffer_changed) {
        AppendRows(added_diagnostic_rows);
    }
    const bool current_view_changed =
        diagnostic_view
        ? diagnostic_buffer_changed
        : log_buffer_changed;
    const bool focused_process_refresh =
        current_view_changed &&
        !filter.process.empty();
    if ((refresh_choices &&
         (log_buffer_changed ||
          diagnostic_buffer_changed)) ||
        focused_process_refresh ||
        process_choices_pending) {
        RefreshProcessChoices();
    }
    if (metrics_view && (::GetTickCount64() - metric_display_tick_ms >= kMetricDisplayRefreshIntervalMs ||
            metrics.Status().capture_generation != metric_display_generation ||
            metrics.Status().active != metric_display_active)) RebuildMetricRows();
    UpdateStatus();
}

void MonitorWindow::Impl::SetControlTextIfChanged(
    ControlId id,
    std::wstring text,
    std::wstring& displayed_text,
    std::wstring_view operation) noexcept {
    if (text == displayed_text) return;
    const HWND control = Child(id);
    if (!::SetWindowTextW(control, text.c_str())) {
        const ULONG error = ::IsWindow(control) ?
            ::GetLastError() :
            ERROR_INVALID_WINDOW_HANDLE;
        diagnostics.Record(
            2, operation,
            error ? error : ERROR_GEN_FAILURE);
        return;
    }
    displayed_text = std::move(text);
}

namespace {

std::wstring_view OperationText(
    std::string_view operation,
    UiLanguage language) noexcept {
    const bool english =
        ResolveUiLanguage(language) ==
        UiLanguage::EnUs;
    if (operation == "monitor.capture") {
        return english ? L"Capture" : L"采集";
    }
    if (operation == "monitor.export") {
        return english
            ? L"Export snapshot"
            : L"导出快照";
    }
    if (operation ==
        "monitor.metrics-export") {
        return english
            ? L"Export metrics"
            : L"导出指标";
    }
    if (operation == "monitor.copy") {
        return english ? L"Copy events" : L"复制事件";
    }
    if (operation == "monitor.clear") {
        return english ? L"Clear view" : L"清空视图";
    }
    return english
        ? L"Monitor operation"
        : L"监控器操作";
}

} // namespace

void MonitorWindow::Impl::UpdateStatus() {
    RefreshCommandState();
    if (metrics_view) { UpdateMetricStatus(); return; }
    auto status = std::format(
        L"{} | {}: {} / {} | {}: {} KiB | {}: {} | {}: {}/{} | {}: {} | {}: {}",
        collector.Running() ? Text(L"采集中", L"Capturing") : Text(L"已停止", L"Stopped"),
        Text(L"显示", L"Visible"), rows.size(), Current().Events().size(),
        Text(L"缓冲", L"Buffer"), Current().Bytes() / 1024,
        Text(L"本地淘汰", L"Local eviction"), diagnostic_view ?
            tools.Evicted() + diagnostics.queue.Evicted() : events.Evicted() + pending.Evicted(),
        Text(L"ETW 丢失(事件/缓冲)", L"ETW lost(events/buffers)"), collector.events_lost.load(), collector.buffers_lost.load(),
        Text(L"解码失败", L"Decode"), collector.decode_errors.load(),
        Text(L"内存分配错误", L"Alloc errors"),
        collector.allocation_errors.load() + diagnostics.allocation_errors.load());
    const size_t new_count =
        NewVisibleEventCount();
    if (paused) {
        status = new_count > 0
            ? std::format(
                  L"{}: {} | {} | {}",
                  Text(
                      L"新增事件",
                      L"New events"),
                  new_count,
                  Text(
                      L"点击“回到最新”继续跟随",
                      L"Choose Back to latest to resume"),
                  status)
            : std::format(
                  L"{} | {}",
                  Text(
                      L"自动跟随已暂停",
                      L"Auto-follow paused"),
                  status);
    }
    if (pending.Size() != 0 ||
        diagnostics.queue.Size() != 0) {
        status += std::format(
            L" | {}: {}",
            Text(
                L"待刷新队列",
                L"UI queue"),
            pending.Size() +
                diagnostics.queue.Size());
    }
    if (filter.activity_id.has_value()) {
        status = std::format(L"{}: {} | {}", Text(L"活动筛选", L"Activity filter"),
            FormatShortGuid(*filter.activity_id), status);
    } else if (
        filter.trace_id.has_value()) {
        status =
            std::format(
                L"{}: {} | {}",
                Text(
                    L"Trace 筛选",
                    L"Trace filter"),
                FormatShortGuid(
                    *filter.trace_id),
                status);
    }
    if (!last_error.empty()) status = std::wstring(Text(L"错误: ", L"ERROR: ")) + last_error + L" | " + status;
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
    SetControlTextIfChanged(
        Status, std::move(status), status_text,
        L"Update monitor status text");
}

std::wstring MonitorWindow::Impl::Cell(const Event& event, int column) const {
    switch (column) {
    case 0: return FormatTime(event.time);
    case 1: return event.process;
    case 2: return std::to_wstring(event.pid);
    case 3: return std::to_wstring(event.tid);
    case 4: return LevelText(event.level);
    case 5: {
        const uint64_t effective_kw = event.keyword != 0 ? event.keyword : std::to_underlying(log::Keyword::General);
        std::wstring cell(CategoryText(effective_kw));
        if (event.opcode == std::to_underlying(log::Opcode::Start)) {
            cell += L":Start";
        } else if (event.opcode == std::to_underlying(log::Opcode::Stop)) {
            cell += L":Stop";
        }
        if (event.activity_id != GUID_NULL) {
            cell += std::format(L" [{}]", FormatShortGuid(event.activity_id));
        }
        if (event.trace_id != GUID_NULL) {
            cell += std::format(
                L" T[{}]",
                FormatShortGuid(
                    event.trace_id));
        }
        return cell;
    }
    default: {
        std::wstring preview =
            std::wstring(
                TraceDepth(
                    event,
                    Current()) *
                    2,
                L' ') +
            event.message.substr(
                0,
                kMonitorPreviewChars);
        std::replace(preview.begin(), preview.end(), L'\r', L' ');
        std::replace(preview.begin(), preview.end(), L'\n', L' ');
        std::replace(preview.begin(), preview.end(), L'\0', L'\x2400');
        return preview;
    }
    }
}

void MonitorWindow::Impl::Notify(NMHDR& header) {
    if (header.idFrom == gsl::narrow_cast<UINT_PTR>(std::to_underlying(MetricList))) { NotifyMetrics(header); return; }
    if (header.idFrom != gsl::narrow_cast<UINT_PTR>(std::to_underlying(List))) return;
    if (header.code == LVN_GETDISPINFOW) {
        auto& info = *reinterpret_cast<NMLVDISPINFOW*>(&header);
        if ((info.item.mask & LVIF_TEXT) && info.item.iItem >= 0 &&
            gsl::narrow_cast<size_t>(info.item.iItem) < rows.size()) {
            if (const auto* event = Current().Find(gsl::at(rows, gsl::narrow_cast<size_t>(info.item.iItem)))) {
                const auto text = Cell(*event, info.item.iSubItem);
                if (info.item.pszText && info.item.cchTextMax > 0) {
                    wcsncpy_s(info.item.pszText, gsl::narrow_cast<size_t>(info.item.cchTextMax),
                        text.c_str(), _TRUNCATE);
                }
            }
        }
    } else if (header.code == LVN_ITEMCHANGED && !updating_rows) {
        const auto& change = *reinterpret_cast<const NMLISTVIEW*>(&header);
        if ((change.uChanged & LVIF_STATE) &&
            ((change.uOldState ^ change.uNewState) & LVIS_SELECTED)) {
            SyncSelectionFromList();
        }
    } else if (header.code == LVN_ODSTATECHANGED && !updating_rows) {
        SyncSelectionFromList();
    }
}

std::vector<Event> MonitorWindow::Impl::CollectSelectedEvents() const {
    std::vector<Event> result;
    const HWND list = Child(List);
    int index = -1;
    while ((index = ListView_GetNextItem(list, index, LVNI_SELECTED)) >= 0) {
        if (gsl::narrow_cast<size_t>(index) < rows.size()) {
            if (const auto* event = Current().Find(gsl::at(rows, gsl::narrow_cast<size_t>(index)))) {
                result.push_back(*event);
            }
        }
    }
    if (result.empty() && selected != 0) {
        if (const auto* event = Current().Find(selected)) {
            result.push_back(*event);
        }
    }
    return result;
}

void MonitorWindow::Impl::UpdateDetails() {
    if (metrics_view) {
        const auto text = MetricDetails();
        ::SetWindowTextW(Child(Details), text.c_str());
        return;
    }
    const auto items = CollectSelectedEvents();
    if (items.size() > 1) {
        std::wstring text = std::format(L"{}: {}\r\n", Text(L"已选择日志项", L"Selected entries"), items.size());
        for (size_t i = 0; i < items.size(); ++i) {
            if (i > 0) text += L"\r\n\r\n";
            const auto& event = gsl::at(items, i);
            text += FormatEventEntry(event, LevelText(event.level));
        }
        ::SetWindowTextW(Child(Details), text.c_str());
    } else if (items.size() == 1) {
        const auto& event = items.front();
        const auto text = FormatEventEntry(event, LevelText(event.level));
        ::SetWindowTextW(Child(Details), text.c_str());
    } else {
        ::SetWindowTextW(Child(Details), L"");
    }
}

} // namespace qiqi::monitor
