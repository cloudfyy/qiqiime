// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/logmonitor/internal.h"
#include "tools/logmonitor/permissions.h"
#include "common/ui/theme.h"
#include "common/ui/window.h"
#include "common/version.h"
#include "common/ui/a11y.h"
#include "common/ui/uiutil.h"

#include <gsl/gsl>
#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <system_error>
#include <uxtheme.h>

namespace qiqi::monitor {
using enum ControlId;
namespace {
constexpr int kWindowMargin = 12;
constexpr int kFilterControlGap = 4;
constexpr int kFilterRowStride = 38;
constexpr int kFilterLabelHeight = 24;
constexpr int kSearchHeight = 28;
constexpr int kFilterDropdownHeight = 240;
constexpr int kFilterGroupGap = 10;
constexpr int kFilterSectionHeight = 42;
constexpr int kMinimumListHeight = 60;
constexpr int kStatusBottomOffset = 30;
constexpr int kStatusHeight = 24;
constexpr WPARAM kDetailsTextLimitChars = 1024 * 1024;
constexpr size_t kFilterControlTextCapacity = 128;
constexpr std::array kLogColumnWidths{180, 140, 72, 72, 80, 145, 420};
struct FilterSize {
    ControlId label;
    ControlId input;
    int label_width;
    int input_width;
    bool fill_row;
};
constexpr std::array kFilterSizes{
    FilterSize{ProcessLabel, Process, 60, 150, false},
    FilterSize{PidLabel, Pid, 28, 82, false},
    FilterSize{LevelLabel, Level, 44, 110, false},
    FilterSize{CategoryLabel, Category, 72, 126, false},
    FilterSize{SearchLabel, Search, 68, 200, true}};
constexpr std::array kMetricFilterSizes{
    FilterSize{MetricInstanceLabel, MetricInstanceFilter, 68, 220, false},
    FilterSize{MetricKindLabel, MetricKindFilter, 52, 150, false},
    FilterSize{MetricOutcomeLabel, MetricOutcomeFilter, 68, 130, false},
    FilterSize{MetricModeLabel, MetricModeFilter, 52, 140, false},
    FilterSize{MetricWindowLabel, MetricWindowFilter, 68, 160, false}};
}

void MonitorWindow::Impl::ReportCommandError(void* context, const char* operation, ULONG error) noexcept {
    auto* self = static_cast<Impl*>(context);
    std::array<wchar_t, kFilterControlTextCapacity> text{};
    size_t count = 0;
    for (const char ch : std::string_view(operation)) {
        if (count == text.size() - 1) break;
        gsl::at(text, count++) = gsl::narrow_cast<wchar_t>(ch);
    }
    self->diagnostics.Record(2, std::wstring_view(text.data(), count), error);
}

const wchar_t* MonitorWindow::Impl::CommandText(ControlId id) const noexcept {
    switch (id) {
    case Start:
        if (collector.Running()) return collector.CollectingMetrics() ?
            Text(L"停止采集 (Logs + Metrics)", L"Stop capture (Logs + Metrics)") :
            Text(L"停止采集 (Logs)", L"Stop capture (Logs)");
        return metrics_view ? Text(L"开始采集 (Logs + Metrics)", L"Start capture (Logs + Metrics)") :
            Text(L"开始采集 (Logs)", L"Start capture (Logs)");
    case Pause: return paused ? Text(L"恢复自动滚动", L"Resume auto-scroll") : Text(L"暂停自动滚动", L"Pause auto-scroll");
    case BackToLatest:
        return Text(L"回到最新", L"Back to latest");
    case Clear: return metrics_view ? Text(L"清空指标", L"Clear metrics") : Text(L"清空", L"Clear");
    case Copy: return Text(L"复制", L"Copy");
    case Export: return metrics_view ? Text(L"导出指标 JSON...", L"Export Metrics JSON...") : Text(L"导出...", L"Export...");
    case Source: return Text(L"输入法日志", L"IME events");
    case DiagnosticsView: return Text(L"工具诊断", L"Diagnostics");
    case MetricsView: return Text(L"指标视图", L"Metrics view");
    case About: return Text(L"关于...", L"About...");
    case SelectAll: return Text(L"全选", L"Select All");
    case FilterActivity: return Text(L"按当前 Trace/活动筛选", L"Filter by selected trace/activity");
    case ClearActivity: return Text(L"清除 Trace/活动筛选", L"Clear trace/activity filter");
    case LanguageAuto: return GetUiStrings(ui_language).dlg_lang_auto;
    case LanguageZh: return GetUiStrings(ui_language).dlg_lang_zh;
    case LanguageEn: return GetUiStrings(ui_language).dlg_lang_en;
    case LanguageFollowIme: return GetUiStrings(ui_language).tool_lang_follow_ime;
    case Exit: return Text(L"退出", L"Exit");
    default: return L"";
    }
}

ToolCommand MonitorWindow::Impl::UiCommand(ControlId id) const noexcept {
    ToolIcon icon = ToolIcon::None;
    switch (id) {
    case Start: icon = collector.Running() ? ToolIcon::Stop : ToolIcon::Start; break;
    case Pause: icon = paused ? ToolIcon::Resume : ToolIcon::Pause; break;
    case BackToLatest: icon = ToolIcon::Reload; break;
    case Clear: icon = ToolIcon::Delete; break;
    case Copy: icon = ToolIcon::Copy; break;
    case Export: icon = ToolIcon::Save; break;
    case Source: icon = ToolIcon::Events; break;
    case DiagnosticsView: icon = ToolIcon::Diagnostics; break;
    case MetricsView: icon = ToolIcon::Metrics; break;
    default: break;
    }
    const bool checked = (id == Start && collector.Running()) || (id == Pause && paused) ||
        (id == Source && !diagnostic_view && !metrics_view) ||
        (id == DiagnosticsView && diagnostic_view && !metrics_view) ||
        (id == MetricsView && metrics_view) ||
        (id == LanguageFollowIme && !language_override) ||
        (id >= LanguageAuto && id <= LanguageEn &&
            language_override == gsl::narrow_cast<UiLanguage>(
                std::to_underlying(id) - std::to_underlying(LanguageAuto)));
    const auto* selected_event = id == FilterActivity ? FirstSelectedEvent() : nullptr;
    bool enabled = true;
    switch (id) {
    case SelectAll: enabled = !metrics_view; break;
    case BackToLatest:
        enabled = !metrics_view && paused;
        break;
    case Copy: enabled = !metrics_view || metric_selected.has_value(); break;
    case FilterActivity:
        enabled =
            metrics_view
                ? SelectedMetricActivity() !=
                    GUID_NULL
                : selected_event &&
                    (selected_event
                         ->activity_id !=
                         GUID_NULL ||
                     selected_event
                         ->trace_id !=
                         GUID_NULL);
        break;
    case ClearActivity:
        enabled =
            !metrics_view &&
            (filter.activity_id
                 .has_value() ||
             filter.trace_id
                 .has_value());
        break;
    default: break;
    }
    const bool radio = id == Source || id == DiagnosticsView || id == MetricsView;
    return {gsl::narrow_cast<UINT>(std::to_underlying(id)), CommandText(id), icon, enabled, checked, radio};
}

void MonitorWindow::Impl::UpdateCommands() {
    const ToolCommand separator{};
    const std::array file{UiCommand(Start), UiCommand(Pause), UiCommand(BackToLatest),
        separator, UiCommand(Export), separator, UiCommand(Exit)};
    const std::array edit{UiCommand(Copy), UiCommand(SelectAll), separator, UiCommand(Clear)};
    const std::array view{UiCommand(Source), UiCommand(MetricsView), UiCommand(DiagnosticsView),
        separator, UiCommand(FilterActivity), UiCommand(ClearActivity)};
    const std::array language{UiCommand(LanguageAuto), UiCommand(LanguageZh), UiCommand(LanguageEn),
        UiCommand(LanguageFollowIme)};
    const std::array help{UiCommand(About)};
    const std::array menus{
        ToolMenu{Text(L"文件(&F)", L"&File"), L'f', file},
        ToolMenu{Text(L"编辑(&E)", L"&Edit"), L'e', edit},
        ToolMenu{Text(L"查看(&V)", L"&View"), L'v', view},
        ToolMenu{Text(L"语言(&L)", L"&Language"), L'l', language, true},
        ToolMenu{Text(L"帮助(&H)", L"&Help"), L'h', help}};
    command_ui.SetMenu(hwnd, menus, theme);
    const std::array buttons{UiCommand(Start), UiCommand(Export), UiCommand(Clear),
        UiCommand(Copy), UiCommand(Pause), UiCommand(BackToLatest), separator,
        UiCommand(Source), UiCommand(MetricsView),
        UiCommand(DiagnosticsView)};
    command_ui.SetToolbar(Child(Toolbar), buttons);
    command_state.reset();
    RefreshCommandState();
}

void MonitorWindow::Impl::RefreshCommandState() {
    const auto* event = FirstSelectedEvent();
    const std::array state{collector.Running(), paused, diagnostic_view,
        metrics_view
            ? SelectedMetricActivity() !=
                GUID_NULL
            : event &&
                (event->activity_id !=
                     GUID_NULL ||
                 event->trace_id !=
                     GUID_NULL),
        filter.activity_id.has_value() ||
            filter.trace_id.has_value(),
        collector.CollectingMetrics(),
        metrics_view,
        metric_selected.has_value()};
    if (command_state == state) return;
    for (const auto id : {Start, Pause, BackToLatest, Source, DiagnosticsView,
             FilterActivity, ClearActivity, MetricsView, Export, Clear,
             SelectAll, Copy})
        command_ui.UpdateCommand(hwnd, UiCommand(id));
    command_state = state;
}

void MonitorWindow::Impl::UpdateIcons() noexcept {
    if (!UpdateWindowBrandIcons(hwnd, instance, theme, small_icon, big_icon)) {
        diagnostics.Record(2, L"Load DPI-scaled brand icons", ::GetLastError());
    }
}

bool MonitorWindow::Impl::Add(const wchar_t* cls, const wchar_t* text, DWORD style, ControlId id) {
    const auto* child = CreateFluentChildControl(hwnd, instance, font.Get(), &theme,
        cls, text, style, 0, 0, 10, 10, std::to_underlying(id));
    if (!child) {
        const DWORD error = ::GetLastError();
        Failure(L"Create monitor control", error);
        return false;
    }
    return true;
}

bool MonitorWindow::Impl::CreateControls(DisplayPreferences preferences) {
    if (!UpdateToolWindowDisplay(nullptr, theme, font, preferences, ::GetDpiForWindow(hwnd), ui_language)) {
        Failure(L"Create monitor font", ERROR_FUNCTION_FAILED);
        return false;
    }
    if (!Add(TOOLBARCLASSNAMEW, L"", TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | TBSTYLE_WRAPABLE |
            CCS_TOP | CCS_NODIVIDER | WS_TABSTOP, Toolbar) ||
        !Add(L"STATIC", Text(L"调整详情区高度", L"Resize details pane"), SS_NOTIFY | WS_TABSTOP, DetailsSplitter) ||
        !Add(L"STATIC", Text(L"进程", L"Process"), SS_LEFT, ProcessLabel) ||
        !Add(L"STATIC", L"PID", SS_LEFT, PidLabel) ||
        !Add(L"STATIC", Text(L"级别", L"Level"), SS_LEFT, LevelLabel) ||
        !Add(L"STATIC", Text(L"分类", L"Category"), SS_LEFT, CategoryLabel) ||
        !Add(L"STATIC", Text(L"消息", L"Message"), SS_LEFT, SearchLabel) ||
        !Add(L"COMBOBOX", L"", CBS_DROPDOWN | CBS_AUTOHSCROLL | CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL, Process) ||
        !Add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL, Pid) ||
        !Add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL, Level) ||
        !Add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL, Category) ||
        !Add(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, Search) ||
        !Add(WC_LISTVIEWW, L"", LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS |
            WS_BORDER | WS_TABSTOP, List) ||
        !Add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL |
            WS_HSCROLL | WS_BORDER | WS_TABSTOP, Details) ||
        !Add(L"STATIC", L"", SS_LEFT, Status)) return false;
    command_ui.InitializeToolbar(Child(Toolbar));
    ::SendMessageW(Child(Details), EM_SETLIMITTEXT, kDetailsTextLimitChars, 0);
    if (!::SetWindowSubclass(Child(DetailsSplitter), SplitterProcedure, 1, reinterpret_cast<DWORD_PTR>(this))) {
        Failure(L"SetWindowSubclass(details splitter)", ERROR_NOT_ENOUGH_MEMORY);
        return false;
    }
    if (!::SetWindowSubclass(Child(Details), DetailsProcedure, 2, reinterpret_cast<DWORD_PTR>(this))) {
        Failure(L"SetWindowSubclass(details)", ERROR_NOT_ENOUGH_MEMORY);
        return false;
    }
    ListView_SetExtendedListViewStyle(Child(List), LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    if (!::SetWindowSubclass(Child(List), ListProcedure, 1, reinterpret_cast<DWORD_PTR>(this))) {
        Failure(L"SetWindowSubclass(list header)", ERROR_NOT_ENOUGH_MEMORY);
        return false;
    }
    std::array<const wchar_t*, 7> columns{
        Text(L"时间 (UTC)", L"Time (UTC)"), Text(L"进程", L"Process"), L"PID", L"TID",
        Text(L"级别", L"Level"), Text(L"分类 / 阶段", L"Category / Stage"), Text(L"消息", L"Message")};
    const HRESULT columns_hr = InsertListViewColumns(Child(List), columns, kLogColumnWidths, theme);
    if (FAILED(columns_hr)) {
        Failure(L"ListView_InsertColumn", gsl::narrow_cast<ULONG>(columns_hr));
        return false;
    }
    if (!CreateMetricControls()) return false;
    if (!SetFluentListRowHeight(Child(List), theme, list_row_images) ||
        !SetFluentListRowHeight(Child(MetricList), theme, metric_row_images)) return false;
    for (const auto id : {Process, Pid, Level, Category, MetricInstanceFilter, MetricKindFilter,
            MetricOutcomeFilter, MetricModeFilter, MetricWindowFilter}) {
        SetFluentComboHeights(Child(id), theme);
    }
    ready = true;
    UpdateIcons();
    ApplyLanguage();
    UpdateTheme();
    if (!::SetTimer(hwnd, kMonitorRefreshTimerId, kMonitorRefreshIntervalMs, nullptr)) {
        Failure(L"SetTimer", ::GetLastError());
        return false;
    }
    return true;
}

void MonitorWindow::Impl::Layout() noexcept {
    if (!ready || updating_layout || ::IsIconic(hwnd)) return;
    updating_layout = true;
    const auto restore = gsl::finally([this]() noexcept { updating_layout = false; });
    RECT rect{};
    ::GetClientRect(hwnd, &rect);
    const auto s = [this](int value) noexcept { return theme.ScalePx(value); };
    const int width = rect.right;
    constexpr auto fixed_controls = std::array{
        Toolbar, MetricSummaryStatus, List, MetricList, DetailsSplitter, Details, Status};
    std::array<std::pair<ControlId, RECT>,
        (kFilterSizes.size() + kMetricFilterSizes.size()) * 2 + fixed_controls.size()> placements{};
    size_t placement_count = 0;
    const auto move = [&](ControlId id, int x, int y, int w, int h) noexcept {
        gsl::at(placements, placement_count++) = {id, {x, y, x + std::max(1, w), y + std::max(1, h)}};
    };
    const int toolbar_height = command_ui.LayoutToolbar(Child(Toolbar), width, theme);
    int filter_top = toolbar_height + s(kWindowMargin);
    const int input_height = FluentControlHeight(theme, kSearchHeight);
    const int row_stride = std::max(s(kFilterRowStride), input_height + s(kFilterGroupGap));
    int filter_left = s(kWindowMargin);
    const auto place_filter = [&](ControlId label, ControlId input, int label_width, int input_width,
                                  bool fill_row = false) noexcept {
        const int label_px = s(label_width);
        const int input_px = s(input_width);
        if (filter_left > s(kWindowMargin) &&
            filter_left + label_px + s(kFilterControlGap) + input_px > width - s(kWindowMargin)) {
            filter_left = s(kWindowMargin);
            filter_top += row_stride;
        }
        const bool stacked = width - s(kWindowMargin) - filter_left - label_px -
            s(kFilterControlGap) < theme.ScaleDipPx(kComfortMinimumTargetDip);
        move(label, filter_left, filter_top + s(kFilterControlGap),
            std::min(label_px, width - s(kWindowMargin) - filter_left), s(kFilterLabelHeight));
        if (stacked) filter_top += s(kFilterLabelHeight + kFilterControlGap);
        const int input_left = stacked ? filter_left : filter_left + label_px + s(kFilterControlGap);
        move(input, input_left, filter_top,
             fill_row ? width - s(kWindowMargin) - input_left :
                std::min(input_px, width - s(kWindowMargin) - input_left),
             fill_row ? input_height : s(kFilterDropdownHeight));
        filter_left = input_left + input_px + s(kFilterGroupGap);
    };
    for (const auto& filter_size : kFilterSizes) {
        ::ShowWindow(Child(filter_size.label), metrics_view ? SW_HIDE : SW_SHOW);
        ::ShowWindow(Child(filter_size.input), metrics_view ? SW_HIDE : SW_SHOW);
        if (!metrics_view) place_filter(filter_size.label, filter_size.input, filter_size.label_width,
            filter_size.input_width, filter_size.fill_row);
    }
    for (const auto& filter_size : kMetricFilterSizes) {
        ::ShowWindow(Child(filter_size.label), metrics_view ? SW_SHOW : SW_HIDE);
        ::ShowWindow(Child(filter_size.input), metrics_view ? SW_SHOW : SW_HIDE);
        if (metrics_view) place_filter(filter_size.label, filter_size.input, filter_size.label_width,
            filter_size.input_width, filter_size.fill_row);
    }
    ::ShowWindow(Child(List), metrics_view ? SW_HIDE : SW_SHOW);
    ::ShowWindow(Child(MetricList), metrics_view ? SW_SHOW : SW_HIDE);
    ::ShowWindow(Child(MetricSummaryStatus), metrics_view ? SW_SHOW : SW_HIDE);
    int top = filter_top + std::max(s(kFilterSectionHeight), input_height + s(kFilterGroupGap));
    if (metrics_view) {
        move(MetricSummaryStatus, s(kWindowMargin), top, width - s(2 * kWindowMargin), s(kMetricSummaryHeight));
        top += s(kMetricSummaryHeight);
    }
    const int splitter_height = FluentControlHeight(theme, kMonitorSplitterHeight);
    const int footer = s(kMonitorDetailsFooterSpace) + splitter_height - s(kMonitorSplitterHeight);
    const int content_height = std::max(gsl::narrow_cast<int>(rect.bottom),
        top + s(kMinimumListHeight + kMonitorMinimumDetailHeight) + footer);
    viewport.Configure(hwnd, content_height, rect.bottom);
    move(Toolbar, 0, 0, width, toolbar_height);
    const int detail_limit_px = std::max(s(kMonitorMinimumDetailHeight),
        content_height - top - footer - s(kMinimumListHeight));
    detail_limit = std::max(kMonitorMinimumDetailHeight,
        ::MulDiv(detail_limit_px, kMonitorMinimumDetailHeight, s(kMonitorMinimumDetailHeight)));
    const int detail = std::min(
        s(std::clamp(detail_height, kMonitorMinimumDetailHeight, detail_limit)), detail_limit_px);
    const int list_bottom = content_height - detail - footer;
    move(List, s(kWindowMargin), top, width - s(2 * kWindowMargin), list_bottom - top);
    move(MetricList, s(kWindowMargin), top, width - s(2 * kWindowMargin), list_bottom - top);
    move(DetailsSplitter, s(kWindowMargin), list_bottom, width - s(2 * kWindowMargin), splitter_height);
    move(Details, s(kWindowMargin), list_bottom + splitter_height, width - s(2 * kWindowMargin), detail);
    move(Status, s(kWindowMargin), content_height - s(kStatusBottomOffset),
        width - s(2 * kWindowMargin), s(kStatusHeight));
    for (const auto& [id, bounds] : std::span(placements).first(placement_count)) {
        viewport.Move(Child(id), bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top);
    }
    ::RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void MonitorWindow::Impl::UpdateTheme() noexcept {
    if (!ready) return;
    const std::array controls{
        Child(List), Child(Process), Child(Pid), Child(Search),
        Child(Details), Child(Level), Child(Category)};
    if (!ApplyToolWindowListAndControlsTheme(hwnd, Child(List), theme, controls)) {
        diagnostics.Record(3, L"SetWindowTheme(control/header)", ERROR_GEN_FAILURE);
    }
    const std::array metric_controls{Child(MetricList), Child(MetricInstanceFilter), Child(MetricKindFilter),
        Child(MetricOutcomeFilter), Child(MetricModeFilter), Child(MetricWindowFilter)};
    if (!ApplyToolWindowListAndControlsTheme(hwnd, Child(MetricList), theme, metric_controls))
        diagnostics.Record(3, L"SetWindowTheme(metric control/header)", ERROR_GEN_FAILURE);
    command_ui.ApplyTheme(hwnd, theme);
}

void MonitorWindow::Impl::RefreshDisplay(bool update_language_menu) {
    if (!ready || updating_display) return;
    const auto config = LoadConfig();
    const auto preferences = NormalizeDisplayPreferences(GetDisplayPreferences(config));
    const auto language = ResolveUiLanguage(language_override.value_or(config.ui_language));
    const bool language_changed = language != ui_language;
    if (!language_changed && !update_language_menu && preferences == theme.display_preferences) return;
    if (language_changed && !update_language_menu && command_ui.MenuActive()) return;
    updating_display = true;
    const auto restore = gsl::finally([this]() noexcept { updating_display = false; });
    if (language_changed || preferences != theme.display_preferences) {
        const auto lists = std::array{Child(List), Child(MetricList)};
        if (!UpdateToolWindowDisplay(hwnd, theme, font, preferences, theme.dpi, language, lists) ||
            !UpdateDisplayTargets()) return;
    }
    if (language_changed || update_language_menu) {
        ui_language = language;
        ApplyLanguage();
    } else {
        Layout();
        UpdateTheme();
    }
}

bool MonitorWindow::Impl::UpdateDisplayTargets() noexcept {
    if (!SetFluentListRowHeight(Child(List), theme, list_row_images) ||
        !SetFluentListRowHeight(Child(MetricList), theme, metric_row_images)) return false;
    for (const auto id : {Process, Pid, Level, Category, MetricInstanceFilter, MetricKindFilter,
            MetricOutcomeFilter, MetricModeFilter, MetricWindowFilter}) {
        SetFluentComboHeights(Child(id), theme);
    }
    return true;
}

void MonitorWindow::Impl::ApplyLanguage() {
    if (!ready) return;
    const auto title = FormatMonitorWindowTitle(ui_language);
    ::SetWindowTextW(hwnd, title.c_str());
    for (const auto& [id, text] : std::array{
        std::pair{ProcessLabel, Text(L"进程", L"Process")},
        std::pair{LevelLabel, Text(L"级别", L"Level")}, std::pair{CategoryLabel, Text(L"分类", L"Category")},
        std::pair{SearchLabel, Text(L"消息", L"Message")},
        std::pair{DetailsSplitter, Text(L"调整详情区高度", L"Resize details pane")}}) {
        ::SetWindowTextW(Child(id), text);
    }
    const auto replace = [&](ControlId id, std::span<const wchar_t* const> items) {
        const HRESULT result = ReplaceComboBoxItems(Child(id), items);
        if (FAILED(result)) throw std::system_error(gsl::narrow_cast<int>(result),
            std::system_category(), "ReplaceComboBoxItems");
    };
    const std::array levels{LevelText(0), LevelText(1), LevelText(2), LevelText(3), LevelText(4), LevelText(5)};
    replace(Level, levels);
    const std::array categories{
        CategoryText(0),
        CategoryText(std::to_underlying(log::Keyword::General)),
        CategoryText(std::to_underlying(log::Keyword::Lifecycle)),
        CategoryText(std::to_underlying(log::Keyword::Input)),
        CategoryText(std::to_underlying(log::Keyword::Composition)),
        CategoryText(std::to_underlying(log::Keyword::Dictionary)),
        CategoryText(std::to_underlying(log::Keyword::Sync)),
        CategoryText(std::to_underlying(log::Keyword::UI)),
        CategoryText(std::to_underlying(log::Keyword::Config)),
        CategoryText(std::to_underlying(log::Keyword::Metrics))};
    replace(Category, categories);
    RefreshProcessChoices(true);
    const std::array<const wchar_t*, 7> columns{
        Text(L"时间 (UTC)", L"Time (UTC)"), Text(L"进程", L"Process"), L"PID", L"TID",
        Text(L"级别", L"Level"), Text(L"分类 / 阶段", L"Category / Stage"), Text(L"消息", L"Message")};
    for (size_t i = 0; i < columns.size(); ++i) {
        std::wstring text(gsl::at(columns, i));
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT;
        column.pszText = text.data();
        ListView_SetColumn(Child(List), gsl::narrow_cast<int>(i), &column);
    }
    ApplyMetricLanguage();
    if (metrics_view) RebuildMetricRows();
    UpdateAccessibility();
    UpdateCommands();
    Layout();
    UpdateTheme();
    UpdateStatus();
    UpdateDetails();
    ::InvalidateRect(Child(List), nullptr, FALSE);
}

void MonitorWindow::Impl::UpdateAccessibility() noexcept {
    const auto apply = [this](
        ControlId id,
        WindowAccessibilityProperties properties) noexcept {
        const HRESULT result = SetWindowAccessibilityProperties(
            Child(id),
            properties);
        if (FAILED(result)) {
            diagnostics.Record(
                3,
                L"Update control accessibility",
                std::bit_cast<ULONG>(result));
        }
    };
    apply(
        Toolbar,
        {
            .name = Text(
                L"日志监视器操作",
                L"Log monitor actions"),
            .help = Text(
                L"包含开始或停止采集、复制、清空、导出和回到最新。",
                L"Start or stop capture, copy, clear, export, and return to latest.")
        });
    apply(
        List,
        {
            .name = Text(L"日志事件列表", L"Log events"),
            .help = Text(
                L"Enter 或 F6 移到详情；Ctrl+End 回到最新；Ctrl+A 全选；Ctrl+C 复制。",
                L"Enter or F6 moves to Details; Ctrl+End returns to latest; Ctrl+A selects all; Ctrl+C copies."),
            .keyboard_shortcut = L"Enter; F6; Ctrl+End; Ctrl+A; Ctrl+C"
        });
    apply(
        MetricList,
        {
            .name = Text(L"性能指标列表", L"Performance metrics"),
            .help = Text(
                L"使用方向键选择指标；Enter 或 F6 移到详情；Ctrl+C 复制。",
                L"Use arrow keys to select a metric; Enter or F6 moves to Details; Ctrl+C copies."),
            .keyboard_shortcut = L"Enter; F6; Ctrl+C"
        });
    apply(
        Details,
        {
            .name = Text(L"所选条目详情", L"Selected entry details"),
            .help = Text(
                L"只读详情。Esc 或 F6 返回列表；Ctrl+C 复制选中详情。",
                L"Read-only details. Escape or F6 returns to the list; Ctrl+C copies selected text."),
            .keyboard_shortcut = L"Escape; F6; Ctrl+C"
        });
    apply(
        DetailsSplitter,
        {
            .name = Text(L"详情区高度", L"Details pane height"),
            .help = Text(
                L"上/下调整高度，Home 最小化，End 最大化。",
                L"Up and Down resize; Home minimizes; End maximizes."),
            .keyboard_shortcut = L"Up; Down; Home; End"
        });
}

void MonitorWindow::Impl::UpdateDpi(UINT dpi, const RECT& proposed) noexcept {
    if (!ready || updating_display) return;
    updating_display = true;
    const auto restore = gsl::finally([this]() noexcept { updating_display = false; });
    const auto lists = std::array{Child(List), Child(MetricList)};
    if (!UpdateToolWindowDisplay(hwnd, theme, font, theme.display_preferences, dpi, ui_language, lists) ||
        !UpdateDisplayTargets()) return;
    UpdateIcons();
    const POINT center{proposed.left + (proposed.right - proposed.left) / 2, proposed.top + (proposed.bottom - proposed.top) / 2};
    const auto monitor = QueryMonitorForPoint(center, hwnd);
    const RECT rect = ClampWindowRectToWorkArea(proposed, monitor.work_area);
    if (!::SetWindowPos(hwnd, nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE)) {
        diagnostics.Record(2, L"Move monitor window to work area", ::GetLastError());
    }
    Layout();
    UpdateTheme();
}

void MonitorWindow::Impl::RecoverDisplay() noexcept {
    if (!ready || updating_display || ::IsIconic(hwnd) || ::IsZoomed(hwnd)) return;
    RECT rect{};
    if (!::GetWindowRect(hwnd, &rect)) {
        diagnostics.Record(2, L"GetWindowRect(display change)", ::GetLastError());
        return;
    }
    const POINT center{rect.left + (rect.right - rect.left) / 2, rect.top + (rect.bottom - rect.top) / 2};
    UpdateDpi(QueryMonitorForPoint(center, hwnd).dpi, rect);
}

} // namespace qiqi::monitor
