// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "common/uia.h"

namespace qiqi::monitor::tests {

namespace {
struct TextUpdateCounter {
    unsigned int count = 0;
    UINT message = WM_SETTEXT;
};

LRESULT CALLBACK CountSetText(
    HWND control,
    UINT message,
    WPARAM wparam,
    LPARAM lparam,
    UINT_PTR,
    DWORD_PTR context) noexcept {
    auto& counter = *reinterpret_cast<TextUpdateCounter*>(context);
    if (message == counter.message) {
        ++counter.count;
    }
    return ::DefSubclassProc(control, message, wparam, lparam);
}

void CheckNoRedundantStatusUpdates(
    const MonitorWindow& window,
    ControlId id) {
    const HWND control = Child(window, id);
    TextUpdateCounter updates{};
    QIQI_TEST_CHECK(::SetWindowSubclass(
        control, CountSetText, 93,
        reinterpret_cast<DWORD_PTR>(&updates)));
    const auto remove_subclass = gsl::finally([=]() noexcept {
        ::RemoveWindowSubclass(control, CountSetText, 93);
    });
    for (int tick = 0; tick < 3; ++tick) {
        ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
    }
    QIQI_TEST_CHECK(updates.count == 0);
    updates = {};
}
}

void TestDisplayPreferences(const MonitorWindow& window) {
    QiQiConfig config = LoadConfig();
    const auto* previous = GetActiveConfigRegistrySubKey();
    const auto subkey = std::format(L"Software\\QiQiIME_Test_MonitorDisplay_{}_{}",
        ::GetCurrentProcessId(), ::GetTickCount64());
    SetConfigRegistrySubKeyOverrideForTest(subkey.c_str());
    const auto restore = gsl::finally([&]() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous);
        ::RegDeleteTreeW(HKEY_CURRENT_USER, subkey.c_str());
        SetHighContrastOverrideForTest(false);
        SetMonitorMetricsOverrideForTest(std::nullopt);
        ::SendMessageW(window.Handle(), WM_SETTINGCHANGE, 0, 0);
    });
    config.ui_theme = UiTheme::Light;
    config.ui_text_scale = UiTextScale::Percent100;
    config.easy_reading = false;
    CheckSaveConfig(config);
    ::SendMessageW(window.Handle(), WM_SETTINGCHANGE, 0, 0);
    const HWND list = Child(window, List);
    const int count = ListView_GetItemCount(list);
    const int selected = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    const auto search = ControlText(Child(window, Search));
    const auto details = ControlText(Child(window, Details));
    const auto pid = ControlText(Child(window, Pid));
    const auto level = ::SendMessageW(Child(window, Level), CB_GETCURSEL, 0, 0);
    QIQI_TEST_CHECK(ListView_SetColumnWidth(list, 0, 137));
    const UINT dpi = ::GetDpiForWindow(window.Handle());
    const auto font_size = [](HWND control) {
        LOGFONTW font{};
        const auto handle = reinterpret_cast<HFONT>(::SendMessageW(control, WM_GETFONT, 0, 0));
        QIQI_TEST_CHECK(::GetObjectW(handle, sizeof(font), &font) == sizeof(font));
        return std::abs(font.lfHeight);
    };
    UiTextScale previous_scale = UiTextScale::Percent100;
    for (const auto& preferences : std::array{
        DisplayPreferences{UiTheme::Light, UiTextScale::Percent150, true},
        DisplayPreferences{UiTheme::Dark, UiTextScale::Percent200, true},
        DisplayPreferences{UiTheme::HighContrast, UiTextScale::Percent200, false}}) {
        const int old_width = ListView_GetColumnWidth(list, 0);
        const int old_font_size = font_size(list);
        config.ui_theme = preferences.theme;
        config.ui_text_scale = preferences.text_scale;
        config.easy_reading = preferences.easy_reading;
        ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        QIQI_TEST_CHECK(font_size(list) == old_font_size);
        CheckSaveConfig(config);
        ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
        for (const auto id : {List, MetricList, Search, Process, Details, Toolbar}) {
            QIQI_TEST_CHECK(font_size(Child(window, id)) ==
                ScaleDisplayPx(kFluentBodyFontSize, dpi, preferences.text_scale));
        }
        QIQI_TEST_CHECK(::SendMessageW(ListView_GetHeader(list), WM_GETFONT, 0, 0) ==
            ::SendMessageW(list, WM_GETFONT, 0, 0));
        QIQI_TEST_CHECK(ListView_GetColumnWidth(list, 0) ==
            ::MulDiv(old_width, TextScalePercent(preferences.text_scale), TextScalePercent(previous_scale)));
        previous_scale = preferences.text_scale;
        const auto appearance = ResolveDisplayAppearance(preferences);
        QIQI_TEST_CHECK(ListView_GetBkColor(list) == appearance.palette.input_bg);
        QIQI_TEST_CHECK(ListView_GetTextColor(list) == appearance.palette.text_primary);
        if (preferences.easy_reading) {
            RECT row{}, input{};
#pragma warning(suppress : 26496) // TB_GETRECT writes through LPARAM.
            RECT button{};
#pragma warning(suppress : 26477) // The Windows ListView macro has a NULL fallback.
            QIQI_TEST_CHECK(ListView_GetSubItemRect(list, selected, 0, LVIR_BOUNDS, &row));
            QIQI_TEST_CHECK(row.bottom - row.top >= ScalePxByDpi(kComfortMinimumTargetDip, dpi));
            QIQI_TEST_CHECK(::GetWindowRect(Child(window, Search), &input));
            QIQI_TEST_CHECK(input.bottom - input.top >= ScalePxByDpi(kComfortMinimumTargetDip, dpi));
            QIQI_TEST_CHECK(::SendMessageW(Child(window, Level), CB_GETITEMHEIGHT,
                gsl::narrow_cast<WPARAM>(-1), 0) >= ScalePxByDpi(kComfortMinimumTargetDip, dpi));
            QIQI_TEST_CHECK(::SendMessageW(Child(window, Toolbar), TB_GETRECT, std::to_underlying(Copy),
                reinterpret_cast<LPARAM>(&button)));
            QIQI_TEST_CHECK(button.bottom - button.top >= ScalePxByDpi(kComfortMinimumTargetDip, dpi));
            QIQI_TEST_CHECK(::SendMessageW(Child(window, Toolbar), TB_GETTEXTROWS, 0, 0) == 1);
        }
        QIQI_TEST_CHECK(ListView_GetItemCount(list) == count);
        QIQI_TEST_CHECK(ListView_GetNextItem(list, -1, LVNI_SELECTED) == selected);
        QIQI_TEST_CHECK(ControlText(Child(window, Search)) == search);
        QIQI_TEST_CHECK(ControlText(Child(window, Details)) == details);
        QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == pid);
        QIQI_TEST_CHECK(::SendMessageW(Child(window, Level), CB_GETCURSEL, 0, 0) == level);
    }
    SetHighContrastOverrideForTest(true);
    ::SendMessageW(window.Handle(), WM_THEMECHANGED, 0, 0);
    QIQI_TEST_CHECK(ListView_GetTextColor(list) == ::GetSysColor(COLOR_WINDOWTEXT));
    QIQI_TEST_CHECK(ListView_GetBkColor(list) == ::GetSysColor(COLOR_WINDOW));
    SetHighContrastOverrideForTest(false);
    config.easy_reading = true;
    CheckSaveConfig(config);
    ::SendMessageW(window.Handle(), WM_SETTINGCHANGE, 0, 0);
    RECT original{};
    QIQI_TEST_CHECK(::GetWindowRect(window.Handle(), &original));
    SetMonitorMetricsOverrideForTest(MonitorMetrics{{0, 0, 420, 300}, dpi});
    QIQI_TEST_CHECK(::SetWindowPos(window.Handle(), nullptr, 0, 0, 420, 300,
        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
    SCROLLINFO scroll{};
    scroll.cbSize = sizeof(scroll);
    scroll.fMask = SIF_ALL;
    QIQI_TEST_CHECK(::GetScrollInfo(window.Handle(), SB_VERT, &scroll));
    QIQI_TEST_CHECK(scroll.nMax > gsl::narrow_cast<int>(scroll.nPage));
    ::SendMessageW(window.Handle(), WM_VSCROLL, SB_BOTTOM, 0);
    QIQI_TEST_CHECK(::GetScrollInfo(window.Handle(), SB_VERT, &scroll) && scroll.nPos > 0);
    RECT input{}, client{};
    QIQI_TEST_CHECK(::GetWindowRect(Child(window, Search), &input));
    ::SendMessageW(window.Handle(), WM_COMMAND,
        MAKEWPARAM(std::to_underlying(Search), EN_SETFOCUS), reinterpret_cast<LPARAM>(Child(window, Search)));
    QIQI_TEST_CHECK(::GetWindowRect(Child(window, Search), &input));
    QIQI_TEST_CHECK(::GetClientRect(window.Handle(), &client));
    ::MapWindowPoints(window.Handle(), nullptr, reinterpret_cast<POINT*>(&client), 2);
    QIQI_TEST_CHECK(input.top >= client.top && input.bottom <= client.bottom);
    SetMonitorMetricsOverrideForTest(std::nullopt);
    QIQI_TEST_CHECK(::SetWindowPos(window.Handle(), nullptr, original.left, original.top,
        original.right - original.left, original.bottom - original.top, SWP_NOZORDER | SWP_NOACTIVATE));
}

void TestDetailsSplitter(const MonitorWindow& window) {
    const HWND splitter = Child(window, DetailsSplitter);
    const HWND list = Child(window, List);
    QIQI_TEST_CHECK(splitter);
    QIQI_TEST_CHECK(::GetDlgItem(window.Handle(), 118) == nullptr);
    const auto bounds = [](HWND control) {
        RECT rect{};
        QIQI_TEST_CHECK(::GetWindowRect(control, &rect));
        return rect;
    };
    const auto height = [&](HWND control) {
        const RECT rect = bounds(control);
        return rect.bottom - rect.top;
    };
    const int count = ListView_GetItemCount(list);
    const int selected = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    const auto details = ControlText(Child(window, Details));
    const auto search = ControlText(Child(window, Search));
    const auto pid = ControlText(Child(window, Pid));
    const auto level = ::SendMessageW(Child(window, Level), CB_GETCURSEL, 0, 0);
    const UINT dpi = ::GetDpiForWindow(window.Handle());
    const int initial_height = height(Child(window, Details));
    const int initial_list_height = height(list);
    const auto drag = [&](int delta) {
        const int center = height(splitter) / 2;
        ::SendMessageW(splitter, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, center));
        QIQI_TEST_CHECK(::GetCapture() == splitter);
        ::SendMessageW(splitter, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(10, gsl::narrow_cast<int64_t>(center) + delta));
        ::SendMessageW(splitter, WM_LBUTTONUP, 0, MAKELPARAM(10, center));
        QIQI_TEST_CHECK(::GetCapture() != splitter);
    };
    ::ShowWindow(window.Handle(), SW_SHOWNOACTIVATE);
    QIQI_TEST_CHECK(::SendMessageW(splitter, WM_GETDLGCODE, 0, 0) == DLGC_WANTARROWS);
    ::SendMessageW(splitter, WM_SETCURSOR, reinterpret_cast<WPARAM>(splitter), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    QIQI_TEST_CHECK(::GetCursor() == ::LoadCursorW(nullptr, IDC_SIZENS));
    drag(-ScalePxByDpi(50, dpi));
    QIQI_TEST_CHECK(height(Child(window, Details)) > initial_height);
    QIQI_TEST_CHECK(height(list) < initial_list_height);
    const RECT list_rect = bounds(list);
    const RECT splitter_rect = bounds(splitter);
    QIQI_TEST_CHECK(list_rect.bottom == splitter_rect.top);
    QIQI_TEST_CHECK(splitter_rect.bottom == bounds(Child(window, Details)).top);
    drag(ScalePxByDpi(50, dpi));
    QIQI_TEST_CHECK(std::abs(height(Child(window, Details)) - initial_height) <= 1);
    drag(-10000);
    QIQI_TEST_CHECK(height(list) >= ScalePxByDpi(60, dpi));
    const int largest = height(Child(window, Details));
    drag(10000);
    QIQI_TEST_CHECK(height(Child(window, Details)) == ScalePxByDpi(60, dpi));
    ::SendMessageW(splitter, WM_KEYDOWN, VK_END, 0);
    QIQI_TEST_CHECK(height(Child(window, Details)) == largest);
    ::SendMessageW(splitter, WM_KEYDOWN, VK_HOME, 0);
    ::SendMessageW(splitter, WM_KEYDOWN, VK_UP, 0);
    QIQI_TEST_CHECK(height(Child(window, Details)) == ScalePxByDpi(70, dpi));
    ::SendMessageW(splitter, WM_KEYDOWN, VK_DOWN, 0);
    QIQI_TEST_CHECK(height(Child(window, Details)) == ScalePxByDpi(60, dpi));
    ::SendMessageW(splitter, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 2));
    QIQI_TEST_CHECK(::GetCapture() == splitter && ::ReleaseCapture());
    ::SendMessageW(splitter, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(10, -100));
    QIQI_TEST_CHECK(height(Child(window, Details)) == ScalePxByDpi(60, dpi));
    for (int i = 0; i < 7; ++i) ::SendMessageW(splitter, WM_KEYDOWN, VK_UP, 0);
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == count);
    QIQI_TEST_CHECK(ListView_GetNextItem(list, -1, LVNI_SELECTED) == selected);
    QIQI_TEST_CHECK(ControlText(Child(window, Details)) == details);
    QIQI_TEST_CHECK(ControlText(Child(window, Search)) == search);
    QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == pid);
    QIQI_TEST_CHECK(::SendMessageW(Child(window, Level), CB_GETCURSEL, 0, 0) == level);
}

void TestDesktopIntegration() {
    SetThemeDarkOverrideForTest(false);
    SetHighContrastOverrideForTest(false);
    const auto restore = gsl::finally([]() noexcept {
        SetThemeDarkOverrideForTest(std::nullopt);
        SetHighContrastOverrideForTest(std::nullopt);
        SetMonitorMetricsOverrideForTest(std::nullopt);
    });
    const RECT negative = ClampWindowRectToWorkArea({-2200, -1200, 100, 100}, {-1600, -900, 0, 0});
    QIQI_TEST_CHECK(negative.left == -1600 && negative.top == -900 && negative.right == 0 && negative.bottom == 0);
    const RECT inside = ClampWindowRectToWorkArea({-1400, -800, -500, -100}, {-1600, -900, 0, 0});
    QIQI_TEST_CHECK(inside.left == -1400 && inside.top == -800 && inside.right == -500);
    QIQI_TEST_CHECK(HasConfigRegistrySubKeyOverride());
    const auto baseline = LoadConfig();
    auto configured = baseline;
    configured.ui_language = UiLanguage::ZhCn;
    CheckSaveConfig(configured);
    MonitorWindow window;
    QIQI_TEST_CHECK(window.Create(::GetModuleHandleW(nullptr)));
    DWORD clipboard_setup_error =
        ERROR_SUCCESS;
    bool clipboard_available =
        false;
    {
        const qiqi::test::
            ScopedTestClipboard
            clipboard_probe(
                window.Handle());
        clipboard_available =
            clipboard_probe.IsOpen();
        clipboard_setup_error =
            clipboard_probe.Error();
    }
    if (!clipboard_available) {
        qiqi::test::
            ReportClipboardSetupFailure(
                clipboard_setup_error);
    }
    const HWND list = Child(window, List);
    const auto check_language = [&](UiLanguage language) {
        QIQI_TEST_CHECK(ControlText(window.Handle()) == FormatMonitorWindowTitle(language));
        const HWND toolbar = Child(window, Toolbar);
        const auto tooltip = reinterpret_cast<HWND>(::SendMessageW(toolbar, TB_GETTOOLTIPS, 0, 0));
        QIQI_TEST_CHECK(tooltip && ::SendMessageW(tooltip, WM_GETFONT, 0, 0) ==
            ::SendMessageW(toolbar, WM_GETFONT, 0, 0));
        LOGFONTW expected{}, actual{};
        QIQI_TEST_CHECK(TryGetLocalizedUiFont(language, expected));
        const auto font = reinterpret_cast<HFONT>(::SendMessageW(ListView_GetHeader(list), WM_GETFONT, 0, 0));
        QIQI_TEST_CHECK(::GetObjectW(font, sizeof(actual), &actual) == sizeof(actual));
        QIQI_TEST_CHECK(LogFontFaceNameView(actual) == LogFontFaceNameView(expected));
    };
    check_language(UiLanguage::ZhCn);
    configured.ui_language = UiLanguage::EnUs;
    CheckSaveConfig(configured);
    ::SendMessageW(window.Handle(), WM_TIMER, kMonitorRefreshTimerId, 0);
    check_language(UiLanguage::EnUs);
    SelectLanguage(window, UiLanguage::ZhCn);
    ::SendMessageW(window.Handle(), WM_TIMER, kMonitorRefreshTimerId, 0);
    check_language(UiLanguage::ZhCn);
    Click(window, LanguageFollowIme);
    check_language(UiLanguage::EnUs);
    CheckSaveConfig(baseline);
    const LONG_PTR list_style = ::GetWindowLongPtrW(list, GWL_STYLE);
    QIQI_TEST_CHECK((list_style & LVS_OWNERDATA) != 0 && (list_style & LVS_SINGLESEL) == 0);
    const UINT initial_dpi = ::GetDpiForWindow(window.Handle());
    QIQI_TEST_CHECK(IconWidth(reinterpret_cast<HICON>(::SendMessageW(window.Handle(), WM_GETICON, ICON_BIG, 0))) == ScalePxByDpi(48, initial_dpi));
    QIQI_TEST_CHECK(Child(window, Copy) == nullptr && Child(window, Toolbar) != nullptr);
    QIQI_TEST_CHECK(::GetDlgItem(window.Handle(), 122) == nullptr);
    QIQI_TEST_CHECK(::GetDlgItem(window.Handle(), 123) == nullptr);
    SelectLanguage(window, UiLanguage::EnUs);
    QIQI_TEST_CHECK(ControlText(window.Handle()).starts_with(L"QiQi Log Monitor v"));
    QIQI_TEST_CHECK(
        ::SendMessageW(
            Child(window, Process),
            CB_GETCOUNT,
            0,
            0) == 1);
    QIQI_TEST_CHECK(
        ControlText(
            Child(window, Process)) ==
        L"All");
    ::SendMessageW(Child(window, Process), CB_SETCURSEL, 0, 0);
    ::SendMessageW(
        window.Handle(), WM_COMMAND,
        MAKEWPARAM(std::to_underlying(Process), CBN_SELCHANGE), 0);
    CheckComboEditCaretAtEnd(Child(window, Process));
    QIQI_TEST_CHECK(
        ControlText(Child(window, Status)).contains(
            L"Alloc errors: 0"));
    ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
    CheckNoRedundantStatusUpdates(window, Status);
    Click(window, MetricsView);
    QIQI_TEST_CHECK(
        ControlText(Child(window, MetricSummaryStatus)).contains(
            L"No metrics capture yet"));
    CheckNoRedundantStatusUpdates(
        window, MetricSummaryStatus);
    CheckNoRedundantStatusUpdates(window, Status);
    Click(window, Source);
    QIQI_TEST_CHECK(CommandName(window, Clear) == L"Clear");
    QIQI_TEST_CHECK(CommandName(window, Copy) == L"Copy");
    QIQI_TEST_CHECK(CommandName(window, LanguageEn) == GetUiStrings(UiLanguage::EnUs).dlg_lang_en);
    Click(window, DiagnosticsView);
    ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
    CheckNoRedundantStatusUpdates(window, Status);
    ::SetWindowTextW(Child(window, Search), L"initialized");
    SelectPid(window, ::GetCurrentProcessId());
    ::SendMessageW(Child(window, Level), CB_SETCURSEL, 4, 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Level), CBN_SELCHANGE), 0);
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 1);
    ListView_SetItemState(list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    {
#pragma warning(suppress : 26496) // Mutated by the Win32 subclass callback through dwRefData.
        TextUpdateCounter updates{.message = LVM_SETITEMCOUNT};
        QIQI_TEST_CHECK(::SetWindowSubclass(list, CountSetText, 94, reinterpret_cast<DWORD_PTR>(&updates)));
        const auto remove_subclass = gsl::finally([list]() noexcept {
            ::RemoveWindowSubclass(list, CountSetText, 94);
        });
        const HWND pid = Child(window, Pid);
        ::SendMessageW(pid, CB_SETCURSEL, gsl::narrow_cast<WPARAM>(-1), 0);
        ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Pid), CBN_SELCHANGE), 0);
        ::SendMessageW(window.Handle(), WM_TIMER, kMonitorRefreshTimerId, 0);
        QIQI_TEST_CHECK(updates.count == 0 && ListView_GetSelectedCount(list) == 1);
    }
    TestDisplayPreferences(window);
    if (clipboard_available) {
        Click(window, Copy);
        const auto single_copied =
            ReadClipboardText(
                window.Handle());
        QIQI_TEST_CHECK(single_copied.contains(L"Monitor initialized") && single_copied.contains(L"PID="));
    }
    // Populate diagnostics without repeatedly accessing the system clipboard.
    for (int i = 0; i < 450; ++i) {
        ::SendMessageW(Child(window, Pid), CB_SETCURSEL, gsl::narrow_cast<WPARAM>(-1), 0);
        ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Pid), CBN_SELCHANGE), 0);
    }
    SelectLanguage(window, UiLanguage::EnUs);
    ::SendMessageW(Child(window, Level), CB_SETCURSEL, 0, 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Level), CBN_SELCHANGE), 0);
    for (int tick = 0;
         tick < 10;
         ++tick) {
        ::SendMessageW(
            window.Handle(),
            WM_TIMER,
            1,
            0);
    }
    ::SetWindowTextW(Child(window, Search), L"");
    QIQI_TEST_CHECK(ListView_GetItemCount(list) >= 405);
    ListView_SetItemState(list, -1, LVIS_SELECTED, LVIS_SELECTED);
    QIQI_TEST_CHECK(ListView_GetSelectedCount(list) >= 405);
    QIQI_TEST_CHECK(ControlText(Child(window, Details)).contains(L"Selected entries: "));
    if (clipboard_available) {
        Click(window, Copy);
        const auto multi_copied =
            ReadClipboardText(
                window.Handle());
        QIQI_TEST_CHECK(multi_copied.contains(L"Monitor initialized") && multi_copied.contains(L"Invalid PID selection") && multi_copied.contains(L"\r\n"));
    }
    ::SendMessageW(Child(window, Level), CB_SETCURSEL, 4, 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Level), CBN_SELCHANGE), 0);
    ListView_SetItemState(list, -1, 0, LVIS_SELECTED);
    QIQI_TEST_CHECK(ListView_GetSelectedCount(list) == 0);
    {
        ::SendMessageW(Child(window, Level), CB_SETCURSEL, 0, 0);
        ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Level), CBN_SELCHANGE), 0);
        const qiqi::test::ScopedKeyboardState keyboard_guard;
        std::array<BYTE, 256> ctrl_down =
            keyboard_guard.OriginalState();
        gsl::at(ctrl_down, VK_CONTROL) = 0x80;
        QIQI_TEST_CHECK(::SetKeyboardState(ctrl_down.data()));
#pragma warning(suppress : 26496) // Mutated by the Win32 subclass callback through dwRefData.
        unsigned int detail_updates = 0;
        const HWND details = Child(window, Details);
        const SUBCLASSPROC count_updates =
            [](HWND control, UINT message, WPARAM wparam, LPARAM lparam,
               UINT_PTR, DWORD_PTR context) noexcept -> LRESULT {
                if (message == WM_SETTEXT) ++*reinterpret_cast<unsigned int*>(context);
                return ::DefSubclassProc(control, message, wparam, lparam);
            };
        QIQI_TEST_CHECK(::SetWindowSubclass(details, count_updates, 91,
                                           reinterpret_cast<DWORD_PTR>(&detail_updates)));
        const auto remove_counter = gsl::finally([=]() noexcept {
            ::RemoveWindowSubclass(details, count_updates, 91);
        });
        const auto select_begin = std::chrono::steady_clock::now();
        ::SendMessageW(list, WM_KEYDOWN, 'A', 0);
        QIQI_TEST_CHECK(std::chrono::steady_clock::now() - select_begin < std::chrono::seconds(1));
        QIQI_TEST_CHECK(detail_updates == 1);
        QIQI_TEST_CHECK(ListView_GetSelectedCount(list) == gsl::narrow_cast<UINT>(ListView_GetItemCount(list)));
        QIQI_TEST_CHECK(ListView_GetSelectedCount(list) >= 405);
        if (clipboard_available) {
            ::SendMessageW(list, WM_KEYDOWN, 'C', 0);
            const auto bulk_copied = ReadClipboardText(window.Handle());
            QIQI_TEST_CHECK(bulk_copied.contains(L"Monitor initialized"));
            const auto copied_count = std::count(bulk_copied.begin(), bulk_copied.end(), L'\n');
            QIQI_TEST_CHECK(gsl::narrow_cast<UINT>(copied_count + 1) == ListView_GetSelectedCount(list));
            ::SendMessageW(list, WM_KEYDOWN, VK_INSERT, 0);
            QIQI_TEST_CHECK(ReadClipboardText(window.Handle()) == bulk_copied);
            Click(window, Copy);
            QIQI_TEST_CHECK(ReadClipboardText(window.Handle()) == bulk_copied);
            ::SendMessageW(window.Handle(), WM_TIMER, 1, 0);
            ::SendMessageW(list, WM_KEYDOWN, 'C', 0);
            QIQI_TEST_CHECK(ReadClipboardText(window.Handle()) == bulk_copied);
            ::SendMessageW(list, WM_KEYDOWN, 'A', 0);
            ::SendMessageW(list, WM_KEYDOWN, 'C', 0);
            QIQI_TEST_CHECK(ListView_GetSelectedCount(list) == gsl::narrow_cast<UINT>(ListView_GetItemCount(list)));
            const auto refreshed_copy = ReadClipboardText(window.Handle());
            size_t record_count = 0;
            const std::wstring record_marker = std::format(L"\tPID={}\tTID=", ::GetCurrentProcessId());
            for (size_t position = 0; (position = refreshed_copy.find(record_marker, position)) != std::wstring::npos;
                 position += record_marker.size()) {
                ++record_count;
            }
            QIQI_TEST_CHECK(record_count == gsl::narrow_cast<size_t>(ListView_GetItemCount(list)));
            QIQI_TEST_CHECK(refreshed_copy.contains(L"Monitor initialized"));
            QIQI_TEST_CHECK(refreshed_copy.contains(std::format(L"Copied {} log record(s) to clipboard",
                                                              copied_count + 1)));
            QIQI_TEST_CHECK(refreshed_copy.size() > bulk_copied.size());
        }
        ::SendMessageW(Child(window, Level), CB_SETCURSEL, 4, 0);
        ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Level), CBN_SELCHANGE), 0);
    }
    ::SendMessageW(Child(window, Pid), CB_SETCURSEL, gsl::narrow_cast<WPARAM>(-1), 0);
    ::SendMessageW(window.Handle(), WM_COMMAND, MAKEWPARAM(std::to_underlying(Pid), CBN_SELCHANGE), 0);
    SelectLanguage(window, UiLanguage::EnUs);
    ::SetWindowTextW(Child(window, Search), L"initialized");
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 1 && ListView_GetSelectedCount(list) == 1);
    QIQI_TEST_CHECK(
        CommandName(window, Pause) ==
        L"Resume auto-scroll");
    SelectLanguage(window, UiLanguage::ZhCn);
    QIQI_TEST_CHECK(CommandName(window, Clear) == L"清空");
    QIQI_TEST_CHECK(CommandName(window, Copy) == L"复制");
    QIQI_TEST_CHECK(CommandName(window, LanguageZh) == GetUiStrings(UiLanguage::ZhCn).dlg_lang_zh);
    QIQI_TEST_CHECK(CommandName(window, Pause) == L"恢复自动滚动");
    QIQI_TEST_CHECK(
        CommandName(window, BackToLatest) ==
        L"回到最新");
    const HWND toolbar =
        Child(window, Toolbar);
    const HWND list_events =
        Child(window, List);
    const HWND details =
        Child(window, Details);
    const HWND splitter =
        Child(window, DetailsSplitter);
    QIQI_TEST_CHECK(
        qiqi::test::UiaSubtreeHasName(
            toolbar,
            L"回到最新"));
    const auto event_list_name =
        qiqi::test::UiaStringProperty(
            list_events,
            UIA_NamePropertyId);
    const auto details_name =
        qiqi::test::UiaStringProperty(
            details,
            UIA_NamePropertyId);
    const auto splitter_name =
        qiqi::test::UiaStringProperty(
            splitter,
            UIA_NamePropertyId);
    QIQI_TEST_CHECK(
        event_list_name != details_name &&
        details_name != splitter_name &&
        event_list_name != splitter_name);
    QIQI_TEST_CHECK(
        event_list_name == L"日志事件列表");
    QIQI_TEST_CHECK(
        qiqi::test::UiaStringProperty(
            list_events,
            UIA_HelpTextPropertyId)
            .contains(
                L"Ctrl+End"));
    QIQI_TEST_CHECK(
        qiqi::test::UiaStringProperty(
            splitter,
            UIA_HelpTextPropertyId)
            .contains(
                L"上/下"));
    const qiqi::test::ScopedKeyboardState keyboard_guard;
    auto shortcut_keys =
        keyboard_guard.OriginalState();
    gsl::at(
        shortcut_keys,
        VK_CONTROL) = 0x80;
    gsl::at(
        shortcut_keys,
        VK_SHIFT) = 0;
    QIQI_TEST_CHECK(
        ::SetKeyboardState(
            shortcut_keys.data()));
    ::SetFocus(list_events);
    ::SendMessageW(
        list_events,
        WM_KEYDOWN,
        VK_END,
        0);
    QIQI_TEST_CHECK(
        CommandName(window, Pause) ==
        L"暂停自动滚动");
    gsl::at(
        shortcut_keys,
        VK_CONTROL) = 0;
    QIQI_TEST_CHECK(
        ::SetKeyboardState(
            shortcut_keys.data()));
    ::SendMessageW(
        list_events,
        WM_KEYDOWN,
        VK_RETURN,
        0);
    QIQI_TEST_CHECK(
        ::GetFocus() == details);
    QIQI_TEST_CHECK(
        CommandName(window, Pause) ==
        L"恢复自动滚动");
    QIQI_TEST_CHECK(
        (::SendMessageW(
             details,
             WM_GETDLGCODE,
             VK_ESCAPE,
             0) &
         DLGC_WANTMESSAGE) != 0);
    ::SendMessageW(
        details,
        WM_KEYDOWN,
        VK_ESCAPE,
        0);
    QIQI_TEST_CHECK(
        ::GetFocus() == list_events);
    ::SendMessageW(
        list_events,
        WM_KEYDOWN,
        VK_F6,
        0);
    QIQI_TEST_CHECK(
        ::GetFocus() == details);
    ::SendMessageW(
        details,
        WM_KEYDOWN,
        VK_F6,
        0);
    QIQI_TEST_CHECK(
        ::GetFocus() == list_events);
    QIQI_TEST_CHECK(CommandName(window, Source) == L"输入法日志");
    QIQI_TEST_CHECK(ControlText(window.Handle()).starts_with(L"奇奇五笔日志监视器 v"));
    QIQI_TEST_CHECK(ControlText(Child(window, Search)) == L"initialized");
    QIQI_TEST_CHECK(ControlText(Child(window, Pid)) == std::to_wstring(::GetCurrentProcessId()));
    QIQI_TEST_CHECK(::SendMessageW(Child(window, Level), CB_GETCURSEL, 0, 0) == 4);
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 1 && ListView_GetNextItem(list, -1, LVNI_SELECTED) == 0);
    QIQI_TEST_CHECK(ControlText(Child(window, Details)).contains(L"信息") &&
        ControlText(Child(window, Details)).contains(L"Monitor initialized"));
    QIQI_TEST_CHECK(ControlText(Child(window, Status)).contains(L"解码失败"));
    QIQI_TEST_CHECK(ControlText(Child(window, DetailsSplitter)) == L"调整详情区高度");
    TestDetailsSplitter(window);
    SetThemeDarkOverrideForTest(true);
    for (const UINT message : {WM_THEMECHANGED, WM_SETTINGCHANGE, WM_SYSCOLORCHANGE, WM_DWMCOLORIZATIONCOLORCHANGED}) {
        ::SendMessageW(window.Handle(), message, 0, 0);
        QIQI_TEST_CHECK(ListView_GetBkColor(list) == kDarkThemePalette.input_bg);
        QIQI_TEST_CHECK(ListView_GetTextColor(list) == kDarkThemePalette.text_primary);
        QIQI_TEST_CHECK(CommandName(window, Clear) == L"清空");
        QIQI_TEST_CHECK(ListView_GetItemCount(list) == 1);
    }
    TestDarkHeader(list);
    SetHighContrastOverrideForTest(true);
    ::SendMessageW(window.Handle(), WM_SYSCOLORCHANGE, 0, 0);
    QIQI_TEST_CHECK(ListView_GetBkColor(list) == ::GetSysColor(COLOR_WINDOW));
    QIQI_TEST_CHECK(ListView_GetTextColor(list) == ::GetSysColor(COLOR_WINDOWTEXT));
    QIQI_TEST_CHECK(
        qiqi::test::UiaStringProperty(
            Child(window, Details),
            UIA_NamePropertyId) ==
        L"所选条目详情");
    SetHighContrastOverrideForTest(false);
    SetThemeDarkOverrideForTest(false);
    ::SendMessageW(window.Handle(), WM_THEMECHANGED, 0, 0);
    QIQI_TEST_CHECK(ListView_GetBkColor(list) == kLightThemePalette.input_bg);
    SelectLanguage(window, UiLanguage::Auto);
    QIQI_TEST_CHECK(CommandName(window, LanguageAuto) == GetUiStrings(UiLanguage::Auto).dlg_lang_auto);
    QIQI_TEST_CHECK(CommandName(window, Clear) ==
        (ResolveUiLanguage(UiLanguage::Auto) == UiLanguage::EnUs ? L"Clear" : L"清空"));
    ::SendMessageW(window.Handle(), WM_SETTINGCHANGE, 0, 0);
    QIQI_TEST_CHECK((::GetMenuState(::GetMenu(window.Handle()), std::to_underlying(LanguageAuto), MF_BYCOMMAND) & MF_CHECKED) != 0);
    const int original_column = ListView_GetColumnWidth(list, 0);
    SetMonitorMetricsOverrideForTest(MonitorMetrics{{-2560, 0, 0, 1440}, 192});
    RECT proposed{-2700, -100, 100, 1600};
    ::SendMessageW(window.Handle(), WM_DPICHANGED, MAKEWPARAM(192, 192), reinterpret_cast<LPARAM>(&proposed));
    RECT actual{};
    ::GetWindowRect(window.Handle(), &actual);
    // The real desktop may impose a smaller maximum track size than the simulated monitor.
    QIQI_TEST_CHECK(actual.left >= -2560 && actual.top >= 0 && actual.right <= 0 && actual.bottom <= 1440);
    QIQI_TEST_CHECK(actual.right > actual.left && actual.bottom > actual.top);
    const int scaled_column = ::MulDiv(original_column, 192, gsl::narrow_cast<int>(initial_dpi));
    QIQI_TEST_CHECK(ListView_GetColumnWidth(list, 0) == scaled_column);
    QIQI_TEST_CHECK(IconWidth(reinterpret_cast<HICON>(::SendMessageW(window.Handle(), WM_GETICON, ICON_BIG, 0))) == 96);
    ::SendMessageW(window.Handle(), WM_DPICHANGED, MAKEWPARAM(192, 192), reinterpret_cast<LPARAM>(&proposed));
    QIQI_TEST_CHECK(ListView_GetColumnWidth(list, 0) == scaled_column);
    SetMonitorMetricsOverrideForTest(MonitorMetrics{{80, 40, 1200, 820}, 96});
    ::SendMessageW(window.Handle(), WM_DISPLAYCHANGE, 0, 0);
    ::GetWindowRect(window.Handle(), &actual);
    QIQI_TEST_CHECK(actual.left >= 80 && actual.top >= 40 && actual.right <= 1200 && actual.bottom <= 820);
    QIQI_TEST_CHECK(IconWidth(reinterpret_cast<HICON>(::SendMessageW(window.Handle(), WM_GETICON, ICON_SMALL, 0))) == 16);
    SetMonitorMetricsOverrideForTest(MonitorMetrics{{100, 70, 900, 570}, 96});
    ::SendMessageW(window.Handle(), WM_SETTINGCHANGE, SPI_SETWORKAREA, 0);
    ::GetWindowRect(window.Handle(), &actual);
    QIQI_TEST_CHECK(actual.left >= 100 && actual.top >= 70 && actual.right <= 900 && actual.bottom <= 570);
    QIQI_TEST_CHECK(ControlText(Child(window, Search)) == L"initialized");
    QIQI_TEST_CHECK(ListView_GetItemCount(list) == 1 && ListView_GetNextItem(list, -1, LVNI_SELECTED) == 0);
    const auto executable = GetModuleFilePath(nullptr).parent_path() / L"QiQiIMELogMonitor.exe";
    const ScopedModule resource(::LoadLibraryExW(executable.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE));
    QIQI_TEST_CHECK(resource);
    const auto icons =
        qiqi::test::InspectIconGroupResource(
            resource.Get());
    QIQI_TEST_CHECK(
        icons.HasHighResolutionFrame());
    const WORD monitor_icon_id =
        icons.high_resolution_id;
    const auto settings_exe = GetModuleFilePath(nullptr).parent_path() / L"QiQiIMESettings.exe";
    if (std::filesystem::exists(settings_exe)) {
        const ScopedModule settings_res(::LoadLibraryExW(settings_exe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE));
        QIQI_TEST_CHECK(settings_res.IsValid());
        const HRSRC mon_frame = ::FindResourceW(resource.Get(), MAKEINTRESOURCEW(monitor_icon_id), RT_ICON);
        const HRSRC set_frame = ::FindResourceW(settings_res.Get(), MAKEINTRESOURCEW(monitor_icon_id), RT_ICON);
        QIQI_TEST_CHECK(mon_frame != nullptr && set_frame != nullptr);
        const DWORD mon_size = ::SizeofResource(resource.Get(), mon_frame);
        const DWORD set_size = ::SizeofResource(settings_res.Get(), set_frame);
        const auto* mon_ptr = static_cast<const BYTE*>(::LockResource(::LoadResource(resource.Get(), mon_frame)));
        const auto* set_ptr = static_cast<const BYTE*>(::LockResource(::LoadResource(settings_res.Get(), set_frame)));
        QIQI_TEST_CHECK(mon_ptr != nullptr && set_ptr != nullptr);
        const bool distinct_icons = (mon_size != set_size) || (std::memcmp(mon_ptr, set_ptr, mon_size) != 0);
        QIQI_TEST_CHECK(distinct_icons);
    }
    QIQI_TEST_CHECK(!log::IsEtwProviderRegistered());
}

} // namespace qiqi::monitor::tests
