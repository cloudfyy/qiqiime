// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/tsf/trace.h"
#include "ime/svc/flowfixture.h"
#include "common/support.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/ui/dpi.h"
#include "common/ui/dialog.h"
#include "common/ui/theme.h"
#include "ime/ui/candobj.h"
#include "ime/ui/fltbarbtn.h"
#include "ime/ui/statusbar.h"

#include <windows.h>
#include <commctrl.h>
#include <gsl/gsl>
#include <array>
#include <limits>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace qiqi::test {

namespace {

HWND FindQuickSettingsMenu() noexcept {
    return FindThreadWindowByClass(kMenuWndClass);
}

void CloseQuickSettingsMenu() {
    const HWND menu = FindQuickSettingsMenu();
    QIQI_TEST_CHECK(menu != nullptr);
    ::SendMessageW(menu, WM_CLOSE, 0, 0);
}

void CheckEraseBackgroundSuppressed(HWND window) {
    RECT client{};
    QIQI_TEST_CHECK(::GetClientRect(window, &client));
    const ScopedWindowDC screen;
    const ScopedMemoryDC dc(::CreateCompatibleDC(screen.Get()));
    const ScopedGdiHandle<HBITMAP> bitmap(::CreateCompatibleBitmap(
        screen.Get(), client.right, client.bottom));
    QIQI_TEST_CHECK(screen && dc && bitmap);
    const ScopedSelectObject selected(dc.Get(), bitmap.Get());
    constexpr COLORREF sentinel = RGB(255, 0, 255);
    QIQI_TEST_CHECK(::SetPixelV(dc.Get(), 2, 2, sentinel));
    QIQI_TEST_CHECK(::SendMessageW(
        window, WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc.Get()), 0) == 1);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 2, 2) == sentinel);
}

void TestStatusBarUI() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    const auto original_theme = detail::ThemeDarkOverrideStorage();
    const auto original_taskbar = detail::TaskbarDarkOverrideStorage();
    const auto restore_theme = gsl::finally([&]() noexcept {
        SetThemeDarkOverrideForTest(original_theme);
        SetTaskbarDarkOverrideForTest(original_taskbar);
    });
    // Load uxtheme.dll, dwmapi.dll, and shcore.dll via ScopedModule RAII in the test process
    const ScopedModule uxtheme_mod(::LoadLibraryW(L"uxtheme.dll"));
    const ScopedModule dwmapi_mod(::LoadLibraryW(L"dwmapi.dll"));
    const ScopedModule shcore_mod(::LoadLibraryW(L"shcore.dll"));

    // 1. Test theme detection & palette switching (OS default, forced Light, forced Dark)
    SetThemeDarkOverrideForTest(std::nullopt);
    std::ignore = IsSystemDarkTheme();
    SetThemeDarkOverrideForTest(false);
    QIQI_TEST_CHECK(!IsSystemDarkTheme());
    QIQI_TEST_CHECK(!GetCurrentThemePalette().is_dark);
    SetThemeDarkOverrideForTest(true);
    QIQI_TEST_CHECK(IsSystemDarkTheme());
    QIQI_TEST_CHECK(GetCurrentThemePalette().is_dark);

    LangBarMenuId clicked_action = static_cast<LangBarMenuId>(0);
    StatusBarUI bar(::GetModuleHandleW(nullptr), [&clicked_action](LangBarMenuId id) {
        clicked_action = id;
    });

    // Disabled by default, but all table-driven icon bitmaps are initialized
    QIQI_TEST_CHECK(!bar.IsVisible());
    for (size_t i = 0; i < StatusBarUI::kIconCount; ++i) {
        const auto kind = static_cast<StatusBarIconKind>(i);
        QIQI_TEST_CHECK(bar.GetIconBitmap(kind) != nullptr);
    }
    QIQI_TEST_CHECK(bar.GetIconBitmap(StatusBarIconKind::Count) == nullptr);
    QIQI_TEST_CHECK(bar.GetIconBitmap(static_cast<StatusBarIconKind>(99)) == nullptr);

    // Verify table-driven HitTestStatusBarIcon geometry and out-of-range bounds guard
    QIQI_TEST_CHECK(StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::HalfWidthMoon, 0.73, 0.0));
    QIQI_TEST_CHECK(!StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::HalfWidthMoon, 0.0, 0.0));
    QIQI_TEST_CHECK(StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::FullWidthSun, 0.0, 0.0));
    QIQI_TEST_CHECK(StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::FullWidthSun, 0.64, 0.0));
    QIQI_TEST_CHECK(!StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::FullWidthSun, 0.48, 0.0));
    QIQI_TEST_CHECK(StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::ChinesePunct, 0.20, 0.08));
    QIQI_TEST_CHECK(!StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::ChinesePunct, -0.34, -0.28));
    QIQI_TEST_CHECK(StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::EnglishPunct, -0.34, 0.22));
    QIQI_TEST_CHECK(StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::EnglishPunct, 0.22, 0.06));
    QIQI_TEST_CHECK(StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::SettingsGear, 0.24, 0.0));
    QIQI_TEST_CHECK(!StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::SettingsGear, 0.0, 0.0));
    QIQI_TEST_CHECK(!StatusBarUI::HitTestStatusBarIcon(StatusBarIconKind::Count, 0.0, 0.0));
    QIQI_TEST_CHECK(!StatusBarUI::HitTestStatusBarIcon(static_cast<StatusBarIconKind>(99), 0.0, 0.0));

    LangBarState st{};
    st.show_status_bar = true;
    st.ui_language = UiLanguage::ZhCn;
    bar.UpdateState(st);
    // Call Show(true) again when window already exists
    bar.Show(true);
    QIQI_TEST_CHECK(bar.IsVisible());
    QIQI_TEST_CHECK(bar.WindowHandle() != nullptr);

    MSG msg{};
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
    CheckEraseBackgroundSuppressed(bar.WindowHandle());

    ::SendMessageW(bar.WindowHandle(), WM_MOUSEACTIVATE, 0, 0);

    // 2. Test that every status-bar point remains client space for the custom drag state machine.
    POINT grip_screen{10, 18};
    ::ClientToScreen(bar.WindowHandle(), &grip_screen);
    QIQI_TEST_CHECK(::SendMessageW(bar.WindowHandle(), WM_NCHITTEST, 0, MAKELPARAM(grip_screen.x, grip_screen.y)) == HTCLIENT);
    QIQI_TEST_CHECK(::SendMessageW(bar.WindowHandle(), WM_SETCURSOR, reinterpret_cast<WPARAM>(bar.WindowHandle()), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE)) == TRUE);

    // Top/bottom blank border and inter-button gaps also stay in client space.
    POINT top_margin_screen{40, 1};
    ::ClientToScreen(bar.WindowHandle(), &top_margin_screen);
    QIQI_TEST_CHECK(::SendMessageW(bar.WindowHandle(), WM_NCHITTEST, 0, MAKELPARAM(top_margin_screen.x, top_margin_screen.y)) == HTCLIENT);

    POINT gap_screen{58, 18};
    ::ClientToScreen(bar.WindowHandle(), &gap_screen);
    QIQI_TEST_CHECK(::SendMessageW(bar.WindowHandle(), WM_NCHITTEST, 0, MAKELPARAM(gap_screen.x, gap_screen.y)) == HTCLIENT);

    POINT btn_screen{40, 18};
    ::ClientToScreen(bar.WindowHandle(), &btn_screen);
    QIQI_TEST_CHECK(::SendMessageW(bar.WindowHandle(), WM_NCHITTEST, 0, MAKELPARAM(btn_screen.x, btn_screen.y)) == HTCLIENT);
    QIQI_TEST_CHECK(::SendMessageW(bar.WindowHandle(), WM_SETCURSOR, reinterpret_cast<WPARAM>(bar.WindowHandle()), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE)) == TRUE);

    ::SendMessageW(bar.WindowHandle(), WM_MOVE, 0, MAKELPARAM(320, 480));
    QIQI_TEST_CHECK(bar.Position().x == 320 && bar.Position().y == 480);

    // 3. Test hover tooltips across Grip [0..22) and all 4 buttons [22..58, 58..94, 94..130, 130..166)
    QIQI_TEST_CHECK(std::wstring(bar.GetTooltipTextForX(-5)).empty());
    QIQI_TEST_CHECK(std::wstring(bar.GetTooltipTextForX(999)).empty());

    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(10, 18));
    QIQI_TEST_CHECK(bar.HoveredZone() == 0);
    QIQI_TEST_CHECK(bar.ActiveTooltipText() == kZhCnStrings.tip_grip);
    QIQI_TEST_CHECK(bar.TooltipWindowHandle() != nullptr);
    ::SendMessageW(bar.TooltipWindowHandle(), WM_MOUSEACTIVATE, 0, 0);
    QIQI_TEST_CHECK(::UpdateWindow(bar.WindowHandle()));
    QIQI_TEST_CHECK(::UpdateWindow(bar.TooltipWindowHandle()));
    RECT pending{};
    QIQI_TEST_CHECK(!::GetUpdateRect(bar.WindowHandle(), &pending, FALSE));
    QIQI_TEST_CHECK(!::GetUpdateRect(bar.TooltipWindowHandle(), &pending, FALSE));
    for (int step = 0; step < 8; ++step) {
        ::SendMessageW(
            bar.WindowHandle(),
            WM_MOUSEMOVE,
            0,
            MAKELPARAM(10 + step, 18));
    }
    QIQI_TEST_CHECK(!::GetUpdateRect(bar.WindowHandle(), &pending, FALSE));
    QIQI_TEST_CHECK(!::GetUpdateRect(bar.TooltipWindowHandle(), &pending, FALSE));

    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(35, 18));
    QIQI_TEST_CHECK(bar.HoveredZone() == 1 && bar.ActiveTooltipText() == kZhCnStrings.tip_mode);
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(70, 18));
    QIQI_TEST_CHECK(bar.HoveredZone() == 2 && bar.ActiveTooltipText() == kZhCnStrings.tip_width);
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(105, 18));
    QIQI_TEST_CHECK(bar.HoveredZone() == 3 && bar.ActiveTooltipText() == kZhCnStrings.tip_punct);
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(145, 18));
    QIQI_TEST_CHECK(bar.HoveredZone() == 4 && bar.ActiveTooltipText() == kZhCnStrings.tip_settings);
    // Move to out-of-range X coordinate while hovered_zone_ >= 0 (exercises UpdateTooltipForZone(-1) branch)
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(300, 18));
    QIQI_TEST_CHECK(bar.HoveredZone() == -1 && bar.ActiveTooltipText().empty());
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(145, 18));

    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    ::SendMessageW(bar.WindowHandle(), WM_MOUSELEAVE, 0, 0);
    QIQI_TEST_CHECK(bar.HoveredZone() == -1 && bar.ActiveTooltipText().empty());

    // 4. Test button clicks: [Grip:0..22] [Cell0:22..58] [Cell1:58..94] [Cell2:94..130] [Cell3:130..166]
    auto send_left_click = [](HWND hwnd, int x, int y) noexcept {
        ::SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        ::SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    };
    send_left_click(bar.WindowHandle(), 10, 18);
    send_left_click(bar.WindowHandle(), 300, 18);
    send_left_click(bar.WindowHandle(), 40, 1);
    send_left_click(bar.WindowHandle(), 58, 18);
    QIQI_TEST_CHECK(clicked_action == static_cast<LangBarMenuId>(0));

    send_left_click(bar.WindowHandle(), 35, 18);
    QIQI_TEST_CHECK(clicked_action == LangBarMenuId::ToggleChinese);
    send_left_click(bar.WindowHandle(), 70, 18);
    QIQI_TEST_CHECK(clicked_action == LangBarMenuId::ToggleFullWidth);
    send_left_click(bar.WindowHandle(), 105, 18);
    QIQI_TEST_CHECK(clicked_action == LangBarMenuId::TogglePunctuation);
    send_left_click(bar.WindowHandle(), 145, 18);
    QIQI_TEST_CHECK(clicked_action == LangBarMenuId::OpenSettings);

    // 4b. Button cells remain clickable through minor pointer jitter; only press points
    // in the grip/gap areas start dragging. PositionChangedCallback also runs on WM_EXITSIZEMOVE.
    POINT reported_pos{-9999, -9999};
    bar.SetPositionChangedCallback([&reported_pos](POINT pt) noexcept {
        reported_pos = pt;
    });
    static_assert(UnpackLongToScreenPoint(PackScreenPointToLong(POINT{320, 480})).x == 320);
    static_assert(UnpackLongToScreenPoint(PackScreenPointToLong(POINT{-1200, -540})).x == -1200);
    static_assert(UnpackLongToScreenPoint(PackScreenPointToLong(POINT{-1200, -540})).y == -540);

    clicked_action = static_cast<LangBarMenuId>(0);
    const POINT before_drag = bar.Position();
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(40, 18));
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(42, 18));
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONUP, 0, MAKELPARAM(42, 18));
    QIQI_TEST_CHECK(bar.Position().x == before_drag.x && bar.Position().y == before_drag.y);
    QIQI_TEST_CHECK(clicked_action == LangBarMenuId::ToggleChinese);

    clicked_action = static_cast<LangBarMenuId>(0);
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(40, 18));
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(70, 38));
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONUP, 0, MAKELPARAM(70, 38));
    QIQI_TEST_CHECK(bar.Position().x == before_drag.x && bar.Position().y == before_drag.y);
    QIQI_TEST_CHECK(clicked_action == static_cast<LangBarMenuId>(0));
    QIQI_TEST_CHECK(reported_pos.x == -9999 && reported_pos.y == -9999);

    clicked_action = static_cast<LangBarMenuId>(0);
    reported_pos = POINT{-9999, -9999};
    const POINT before_grip_drag = bar.Position();
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 18));
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(16, 20));
    QIQI_TEST_CHECK(
        bar.Position().x != before_grip_drag.x ||
        bar.Position().y != before_grip_drag.y);
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONUP, 0, MAKELPARAM(16, 20));
    QIQI_TEST_CHECK(clicked_action == static_cast<LangBarMenuId>(0));
    QIQI_TEST_CHECK(reported_pos.x == bar.Position().x && reported_pos.y == bar.Position().y);

    // Test SetPosition and WM_EXITSIZEMOVE callback notification
    reported_pos = POINT{-9999, -9999};
    bar.SetPosition(POINT{260, 340});
    ::SendMessageW(bar.WindowHandle(), WM_EXITSIZEMOVE, 0, 0);
    QIQI_TEST_CHECK(reported_pos.x == bar.Position().x && reported_pos.y == bar.Position().y);

    // 4c. Test WM_CAPTURECHANGED and orphan WM_LBUTTONUP (without prior WM_LBUTTONDOWN)
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(40, 18));
    ::SendMessageW(bar.WindowHandle(), WM_CAPTURECHANGED, 0, 0);
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONUP, 0, MAKELPARAM(40, 18));
    QIQI_TEST_CHECK(clicked_action == static_cast<LangBarMenuId>(0));

    // Also test out-of-bounds WM_NCHITTEST (negative coordinates return HTCLIENT)
    POINT neg_screen{-10, -10};
    ::ClientToScreen(bar.WindowHandle(), &neg_screen);
    QIQI_TEST_CHECK(::SendMessageW(bar.WindowHandle(), WM_NCHITTEST, 0, MAKELPARAM(neg_screen.x, neg_screen.y)) == HTCLIENT);

    // 5. Test themed right-click context menu & WM_RBUTTONUP / WM_NCRBUTTONUP / WM_COMMAND / WM_SETTINGCHANGE
    ScopedGdiHandle<HBRUSH> menu_brush;
    ScopedMenu popup_menu = bar.BuildContextMenu(menu_brush);
    QIQI_TEST_CHECK(popup_menu.IsValid() && menu_brush.IsValid());
    QIQI_TEST_CHECK(::GetMenuItemCount(popup_menu.Get()) == 9);
    QIQI_TEST_CHECK((::GetMenuState(popup_menu.Get(),
        static_cast<UINT>(LangBarMenuId::ToggleStatusBar), MF_BYCOMMAND) & MF_CHECKED) != 0);

    ::SetTimer(nullptr, 3, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        ::KillTimer(nullptr, id);
        CloseQuickSettingsMenu();
    });
    ::SendMessageW(bar.WindowHandle(), WM_RBUTTONUP, 0, MAKELPARAM(35, 18));

    ::SetTimer(nullptr, 4, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        ::KillTimer(nullptr, id);
        CloseQuickSettingsMenu();
    });
    ::SendMessageW(bar.WindowHandle(), WM_NCRBUTTONUP, HTCAPTION, MAKELPARAM(grip_screen.x, grip_screen.y));

    ::SendMessageW(bar.WindowHandle(), WM_COMMAND, MAKEWPARAM(static_cast<UINT>(LangBarMenuId::ToggleUiLanguage), 0), 0);
    QIQI_TEST_CHECK(clicked_action == LangBarMenuId::ToggleUiLanguage);

    // Test DestroyBarWindow followed by re-Show(true) when pos_initialized_ is already true
    QIQI_TEST_CHECK(bar.DestroyBarWindow());
    bar.Show(true);
    QIQI_TEST_CHECK(bar.WindowHandle() != nullptr);

    // Test Light theme + English UI rendering and tooltips
    SetThemeDarkOverrideForTest(false);
    ::SendMessageW(bar.WindowHandle(), WM_SETTINGCHANGE, 0, 0);
    st.ui_language = UiLanguage::EnUs;
    st.chinese_mode = false;
    st.full_width = true;
    st.chinese_punct = false;
    bar.UpdateState(st);
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(35, 18));
    QIQI_TEST_CHECK(bar.ActiveTooltipText() == kEnUsStrings.tip_mode);
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    for (const bool app_dark : {false, true}) {
        SetThemeDarkOverrideForTest(app_dark);
        SetTaskbarDarkOverrideForTest(!app_dark);
        for (const UINT message : {WM_SETTINGCHANGE, WM_THEMECHANGED}) {
            ::SendMessageW(bar.WindowHandle(), message, 0, 0);
            ::RedrawWindow(bar.WindowHandle(), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            RECT client{};
            QIQI_TEST_CHECK(::GetClientRect(bar.WindowHandle(), &client));
            const ScopedWindowDC dc(bar.WindowHandle());
            QIQI_TEST_CHECK(::GetPixel(dc.Get(), 2, client.bottom / 2) == GetThemePalette(app_dark).window_bg);
        }
    }
    SetThemeDarkOverrideForTest(std::nullopt);
    st.show_status_bar = false;
    bar.UpdateState(st);
    QIQI_TEST_CHECK(!bar.IsVisible());
    bar.DestroyBarWindow();
}

void TestStatusBarBoundariesAtDifferentDpis() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    auto original_monitor = std::exchange(detail::MonitorMetricsOverrideStorage(), std::nullopt);
    const auto restore_monitor = gsl::finally([&original_monitor]() noexcept {
        SetMonitorMetricsOverrideForTest(std::move(original_monitor));
    });
    const std::array<LangBarMenuId, 4> actions{
        LangBarMenuId::ToggleChinese, LangBarMenuId::ToggleFullWidth,
        LangBarMenuId::TogglePunctuation, LangBarMenuId::OpenSettings
    };

    for (const UINT dpi : {96u, 120u, 144u, 192u}) {
        SetMonitorMetricsOverrideForTest(MonitorMetrics{RECT{0, 0, 1920, 1080}, dpi});
        std::vector<LangBarMenuId> clicked;
        StatusBarUI bar(::GetModuleHandleW(nullptr), [&clicked](LangBarMenuId action) {
            clicked.push_back(action);
        });
        LangBarState state{};
        state.show_status_bar = true;
        for (const UiLanguage language : {UiLanguage::ZhCn, UiLanguage::EnUs}) {
            state.ui_language = language;
            bar.UpdateState(state);
            QIQI_TEST_CHECK(bar.WindowHandle() != nullptr);
            QIQI_TEST_CHECK(bar.CurrentDpi() == dpi);
            QIQI_TEST_CHECK(bar.CurrentWidth() == ScalePxByDpi(StatusBarUI::kBarWidth, dpi));
            QIQI_TEST_CHECK(bar.CurrentHeight() == ScalePxByDpi(StatusBarUI::kBarHeight, dpi));

            const auto& strings = GetUiStrings(language);
            const std::array<const wchar_t*, 5> tips{
                strings.tip_grip, strings.tip_mode, strings.tip_width,
                strings.tip_punct, strings.tip_settings
            };
            const int offset = ScalePxByDpi(StatusBarUI::kButtonsOffset, dpi);
            const int cell_width = ScalePxByDpi(StatusBarUI::kCellWidth, dpi);
            for (size_t zone = 0; zone < tips.size(); ++zone) {
                const int left = zone == 0 ? 0 : offset + (static_cast<int>(zone) - 1) * cell_width;
                const int right = zone == 0 ? offset : left + cell_width;
                for (const int x : {left, right - 1}) {
                    QIQI_TEST_CHECK(std::wstring(bar.GetTooltipTextForX(x)) == gsl::at(tips, zone));
                }
                if (zone != 0) {
                    const int x = left + cell_width / 2;
                    const int y = bar.CurrentHeight() / 2;
                    const size_t previous_clicks = clicked.size();
                    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
                    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONUP, 0, MAKELPARAM(x, y));
                    QIQI_TEST_CHECK(clicked.size() == previous_clicks + 1);
                    QIQI_TEST_CHECK(clicked.back() == gsl::at(actions, zone - 1));
                }
            }
            const int center_y = bar.CurrentHeight() / 2;
            for (const int x : {-1, bar.CurrentWidth(), bar.CurrentWidth() + cell_width}) {
                QIQI_TEST_CHECK(std::wstring(bar.GetTooltipTextForX(x)).empty());
                const size_t previous_clicks = clicked.size();
                ::SendMessageW(bar.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, center_y));
                ::SendMessageW(bar.WindowHandle(), WM_LBUTTONUP, 0, MAKELPARAM(x, center_y));
                QIQI_TEST_CHECK(clicked.size() == previous_clicks);
            }
            state.show_emoji = true;
            state.emoji_hotkey_registered = true;
            bar.UpdateState(state);
            const int emoji_x = offset + 3 * cell_width + cell_width / 2;
            const auto anchor = bar.EmojiButtonAnchor();
            QIQI_TEST_CHECK(anchor && anchor->right - anchor->left == cell_width &&
                std::wstring_view(bar.GetTooltipTextForX(emoji_x)) == strings.tip_emoji_hotkey);
            const size_t before = clicked.size();
            ::SendMessageW(bar.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(emoji_x, center_y));
            ::SendMessageW(bar.WindowHandle(), WM_LBUTTONUP, 0, MAKELPARAM(emoji_x, center_y));
            QIQI_TEST_CHECK(clicked.size() == before + 1 && clicked.back() == LangBarMenuId::OpenEmoji);
            state.show_emoji = false;
            state.emoji_hotkey_registered = false;
            bar.UpdateState(state);
            QIQI_TEST_CHECK(!bar.EmojiButtonAnchor() &&
                std::wstring_view(bar.GetTooltipTextForX(emoji_x)) == strings.tip_settings);
        }
    }
}

void TestStatusBarContextMenuState() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    StatusBarUI bar(::GetModuleHandleW(nullptr));
    for (const UiLanguage language : {UiLanguage::ZhCn, UiLanguage::EnUs}) {
        for (const PrimaryDict dict : {PrimaryDict::Jidian, PrimaryDict::Haifeng, PrimaryDict::BuiltinOnly}) {
            for (const bool enabled : {false, true}) {
                LangBarState state{};
                state.ui_language = language;
                state.primary_dict = dict;
                state.chinese_mode = enabled;
                state.full_width = enabled;
                state.chinese_punct = enabled;
                state.enable_jidian_extra = enabled;
                // Menu construction must also work without creating a status bar window.
                bar.UpdateState(state);
                const auto& strings = GetUiStrings(language);
                struct ExpectedItem {
                    LangBarMenuId id;
                    const wchar_t* text;
                    bool checked;
                    bool enabled;
                };
                const std::array<ExpectedItem, 8> items{{
                    {LangBarMenuId::ToggleChinese, strings.menu_toggle_chinese, enabled, true},
                    {LangBarMenuId::ToggleFullWidth, strings.menu_toggle_full_width, enabled, true},
                    {LangBarMenuId::TogglePunctuation, strings.menu_toggle_punct, enabled, true},
                    {LangBarMenuId::ToggleStatusBar, strings.menu_toggle_status_bar, false, true},
                    {LangBarMenuId::ToggleUiLanguage, strings.menu_toggle_ui_lang, false, true},
                    {LangBarMenuId::OpenSettings, strings.menu_open_settings, false, true},
                    {LangBarMenuId::OpenHelp, strings.menu_open_help, false, true},
                    {LangBarMenuId::OpenAbout, strings.menu_open_about, false, true}
                }};

                ScopedGdiHandle<HBRUSH> brush;
                ScopedMenu menu = bar.BuildContextMenu(brush);
                QIQI_TEST_CHECK(menu.IsValid() && brush.IsValid());
                QIQI_TEST_CHECK(::GetMenuItemCount(menu.Get()) == 9);
                QIQI_TEST_CHECK((::GetMenuState(menu.Get(), 3, MF_BYPOSITION) & MF_SEPARATOR) != 0);
                for (const auto id : {LangBarMenuId::DictJidian, LangBarMenuId::DictHaifeng,
                                      LangBarMenuId::ToggleExtraDict}) {
                    QIQI_TEST_CHECK(::GetMenuState(menu.Get(), static_cast<UINT>(id), MF_BYCOMMAND) ==
                                    static_cast<UINT>(-1));
                }
                for (const auto& item : items) {
                    const UINT flags = ::GetMenuState(menu.Get(), static_cast<UINT>(item.id), MF_BYCOMMAND);
                    QIQI_TEST_CHECK(flags != static_cast<UINT>(-1));
                    QIQI_TEST_CHECK(((flags & MF_CHECKED) != 0) == item.checked);
                    QIQI_TEST_CHECK(((flags & (MF_GRAYED | MF_DISABLED)) == 0) == item.enabled);
                    std::array<wchar_t, 256> text{};
                    QIQI_TEST_CHECK(::GetMenuStringW(
                                        menu.Get(), static_cast<UINT>(item.id), text.data(),
                                        gsl::narrow_cast<int>(text.size()), MF_BYCOMMAND) > 0);
                    QIQI_TEST_CHECK(std::wstring(text.data()) == item.text);
                }
                MENUINFO info{};
                info.cbSize = sizeof(info);
                info.fMask = MIM_BACKGROUND;
                QIQI_TEST_CHECK(::GetMenuInfo(menu.Get(), &info));
                QIQI_TEST_CHECK(info.hbrBack == brush.Get());
                QIQI_TEST_CHECK(bar.WindowHandle() == nullptr);
            }
        }
    }
}

void TestStatusBarTooltipLifecycle() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    StatusBarUI bar(::GetModuleHandleW(nullptr));
    LangBarState state{};
    state.show_status_bar = true;
    state.ui_language = UiLanguage::EnUs;
    bar.UpdateState(state);
    QIQI_TEST_CHECK(bar.WindowHandle() != nullptr);
    QIQI_TEST_CHECK(::IsWindowVisible(bar.WindowHandle()));
    QIQI_TEST_CHECK(::SendMessageW(bar.WindowHandle(), WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE);
    const int x = ScalePxByDpi(StatusBarUI::kButtonsOffset + 1, bar.CurrentDpi());
    const auto show_tooltip = [&bar, x]() {
        ::SendMessageW(bar.WindowHandle(), WM_MOUSELEAVE, 0, 0);
        ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(x, 1));
        QIQI_TEST_CHECK(bar.HoveredZone() == 1);
        QIQI_TEST_CHECK(!bar.ActiveTooltipText().empty());
        QIQI_TEST_CHECK(bar.TooltipWindowHandle() != nullptr);
        QIQI_TEST_CHECK(::IsWindowVisible(bar.TooltipWindowHandle()));
        QIQI_TEST_CHECK(::SendMessageW(bar.TooltipWindowHandle(), WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE);
    };
    const auto check_tooltip_hidden = [&bar]() {
        QIQI_TEST_CHECK(bar.ActiveTooltipText().empty());
        QIQI_TEST_CHECK(!::IsWindowVisible(bar.TooltipWindowHandle()));
    };

    show_tooltip();
    QIQI_TEST_CHECK(bar.ActiveTooltipText() == GetUiStrings(UiLanguage::EnUs).tip_mode);
    CheckEraseBackgroundSuppressed(bar.TooltipWindowHandle());
    state.ui_language = UiLanguage::ZhCn;
    bar.UpdateState(state);
    check_tooltip_hidden();
    show_tooltip();
    QIQI_TEST_CHECK(bar.ActiveTooltipText() == GetUiStrings(UiLanguage::ZhCn).tip_mode);
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, 1));
    ::SendMessageW(bar.WindowHandle(), WM_LBUTTONUP, 0, MAKELPARAM(x, 1));
    check_tooltip_hidden();
    show_tooltip();
    ::SendMessageW(bar.WindowHandle(), WM_MOVE, 0, MAKELPARAM(100, 100));
    check_tooltip_hidden();
    show_tooltip();
    ::SendMessageW(bar.WindowHandle(), WM_NCMOUSELEAVE, 0, 0);
    QIQI_TEST_CHECK(bar.HoveredZone() == -1);
    check_tooltip_hidden();
    show_tooltip();
    bar.Show(false);
    QIQI_TEST_CHECK(!bar.IsVisible() && !::IsWindowVisible(bar.WindowHandle()));
    check_tooltip_hidden();

    bar.Show(true);
    show_tooltip();
    QIQI_TEST_CHECK(::DestroyWindow(bar.TooltipWindowHandle()));
    QIQI_TEST_CHECK(!bar.TooltipWindowHandle() && bar.ActiveTooltipText().empty());
    show_tooltip();
    const HWND recreated_bar = bar.WindowHandle();
    QIQI_TEST_CHECK(::DestroyWindow(recreated_bar));
    QIQI_TEST_CHECK(!bar.WindowHandle() && !bar.TooltipWindowHandle());
    bar.Show(true);
    show_tooltip();
    const HWND old_window = bar.WindowHandle();
    const HWND old_tooltip = bar.TooltipWindowHandle();
    bool wrong_thread_destroyed = true;
    {
        const std::jthread worker([&]() { wrong_thread_destroyed = bar.DestroyBarWindow(); });
    }
    QIQI_TEST_CHECK(!wrong_thread_destroyed && ::IsWindow(old_window) && ::IsWindow(old_tooltip));
    QIQI_TEST_CHECK(bar.DestroyBarWindow());
    QIQI_TEST_CHECK(!::IsWindow(old_window) && !::IsWindow(old_tooltip));
    QIQI_TEST_CHECK(bar.WindowHandle() == nullptr && bar.TooltipWindowHandle() == nullptr);
    QIQI_TEST_CHECK(!bar.IsVisible() && bar.HoveredZone() == -1);
    QIQI_TEST_CHECK(bar.ActiveTooltipText().empty());
    bar.DestroyBarWindow();
    bar.Show(true);
    show_tooltip();
}

void TestMultiMonitorAndPerMonitorDpi() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    // Simulate a secondary monitor located to the left/top of primary monitor (negative coordinates) at 144 DPI (150%)
    MonitorMetrics secondary_mon{};
    secondary_mon.work_area = RECT{-1920, -1080, 0, 0};
    secondary_mon.dpi = 144;
    SetMonitorMetricsOverrideForTest(secondary_mon);

    // 1. CandidateUI on negative-coordinate high-DPI secondary monitor
    auto cand_ui = MakeComObject<CandidateUI>(::GetModuleHandleW(nullptr));
    QIQI_TEST_CHECK(SUCCEEDED(cand_ui->Show(TRUE)));
    cand_ui->SetCandidates(L"abcd", {L"一", L"二", L"三"}, 5, 0, 0);

    // Move near bottom-right of secondary monitor -> should flip above and clamp within [-1920..0, -1080..0]
    const RECT near_bottom_right{-50, -20, -10, -2};
    cand_ui->MoveWindowTo(near_bottom_right);
    const auto check_candidate_bounds = [&](UINT dpi) {
        RECT window{};
        RECT client{};
        QIQI_TEST_CHECK(::GetWindowRect(cand_ui->WindowHandle(), &window));
        QIQI_TEST_CHECK(::GetClientRect(cand_ui->WindowHandle(), &client));
        QIQI_TEST_CHECK(window.right - window.left == cand_ui->CurrentWidth() &&
                        window.bottom - window.top == cand_ui->CurrentHeight());
        QIQI_TEST_CHECK(window.left >= secondary_mon.work_area.left &&
                        window.right <= secondary_mon.work_area.right &&
                        window.top >= secondary_mon.work_area.top && window.bottom <= near_bottom_right.top);
        QIQI_TEST_CHECK(cand_ui->CurrentWidth() >= ScalePxByDpi(CandidateUI::kPopupWidth, dpi));
        QIQI_TEST_CHECK(cand_ui->ContentHeight() == cand_ui->CurrentHeight() && cand_ui->ScrollOffset() == 0);
        for (size_t i = 0; i < 3; ++i) {
            const RECT item = cand_ui->CandidateRect(i);
            QIQI_TEST_CHECK(item.left >= client.left && item.top >= client.top &&
                            item.right <= client.right && item.bottom <= client.bottom &&
                            item.right > item.left && item.bottom > item.top);
        }
    };
    check_candidate_bounds(144);
    const int candidate_width_144 = cand_ui->CurrentWidth();
    const int candidate_height_144 = cand_ui->CurrentHeight();

    // Also test WM_DPICHANGED with suggested RECT* on CandidateUI
    RECT suggested_cand{-1500, -800, -1000, -700};
    if (cand_ui->WindowHandle()) {
        ::SendMessageW(
            cand_ui->WindowHandle(),
            WM_DPICHANGED,
            MAKEWPARAM(192, 192),
            reinterpret_cast<LPARAM>(&suggested_cand));
        check_candidate_bounds(192);
        QIQI_TEST_CHECK(cand_ui->CurrentWidth() > candidate_width_144 &&
                        cand_ui->CurrentHeight() > candidate_height_144);
    }
    cand_ui->DestroyPopupWindow();
    QIQI_TEST_CHECK(cand_ui.Detach()->Release() == 0);

    // 2. StatusBarUI on negative-coordinate high-DPI secondary monitor
    StatusBarUI bar(::GetModuleHandleW(nullptr));
    LangBarState st{};
    st.show_status_bar = true;
    bar.UpdateState(st);
    QIQI_TEST_CHECK(bar.CurrentDpi() == 144);
    QIQI_TEST_CHECK(bar.CurrentWidth() == ScalePxByDpi(StatusBarUI::kBarWidth, 144));
    QIQI_TEST_CHECK(bar.Position().x >= secondary_mon.work_area.left &&
                    bar.Position().x + bar.CurrentWidth() <= secondary_mon.work_area.right);
    QIQI_TEST_CHECK(bar.Position().y >= secondary_mon.work_area.top &&
                    bar.Position().y + bar.CurrentHeight() <= secondary_mon.work_area.bottom);

    // Drag status bar near top of secondary monitor and trigger tooltip (flips below bar and clamps to work_area)
    if (bar.WindowHandle()) {
        ::SendMessageW(bar.WindowHandle(), WM_MOVE, 0, MAKELPARAM(-1910, -1075));
        ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(45, 18));
        QIQI_TEST_CHECK(!bar.ActiveTooltipText().empty());

        // Simulate moving to a higher-DPI monitor, then removing space from its work area.
        SetMonitorMetricsOverrideForTest(MonitorMetrics{RECT{-2560, -1440, 0, 0}, 192});
        RECT suggested_bar{-1200, -600, -900, -550};
        ::SendMessageW(
            bar.WindowHandle(),
            WM_DPICHANGED,
            MAKEWPARAM(192, 192),
            reinterpret_cast<LPARAM>(&suggested_bar));
        QIQI_TEST_CHECK(bar.CurrentDpi() == 192);
        QIQI_TEST_CHECK(bar.CurrentWidth() == ScalePxByDpi(StatusBarUI::kBarWidth, 192));

        SetMonitorMetricsOverrideForTest(MonitorMetrics{RECT{-1800, -1000, -1000, 0}, 192});
        ::SendMessageW(bar.WindowHandle(), WM_DISPLAYCHANGE, 32, MAKELPARAM(1920, 1080));
        QIQI_TEST_CHECK(bar.Position().x + bar.CurrentWidth() <= -1000);
        QIQI_TEST_CHECK(bar.Position().y + bar.CurrentHeight() <= 0);
    }
    bar.DestroyBarWindow();

    {
        const ScopedWindow about_dlg(CreateAboutWindow(::GetModuleHandleW(nullptr), nullptr, UiLanguage::ZhCn));
        QIQI_TEST_CHECK(about_dlg.IsValid());
        RECT about_rc{};
        ::GetWindowRect(about_dlg.Get(), &about_rc);
        QIQI_TEST_CHECK(about_rc.left >= secondary_mon.work_area.left &&
                        about_rc.right <= secondary_mon.work_area.right);
    }

    SetMonitorMetricsOverrideForTest(std::nullopt);

    // Also test QueryActiveMonitor with a non-null parent window and fallback_hwnd DPI query
    {
        const ScopedWindow parent_dlg(CreateAboutWindow(::GetModuleHandleW(nullptr), nullptr, UiLanguage::ZhCn));
        QIQI_TEST_CHECK(parent_dlg.IsValid());
        const MonitorMetrics parent_mon = QueryActiveMonitor(parent_dlg.Get());
        QIQI_TEST_CHECK(parent_mon.dpi > 0);
        QIQI_TEST_CHECK(GetDpiForMonitorHandle(nullptr, parent_dlg.Get()) > 0);
    }
}

} // namespace

void RunStatusBarUITests() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    TestStatusBarUI();
    TestStatusBarBoundariesAtDifferentDpis();
    TestStatusBarContextMenuState();
    TestStatusBarTooltipLifecycle();
    TestMultiMonitorAndPerMonitorDpi();
}

void RunMmcUiTests() {
    const TsfTestCaseTrace trace(__func__);
    const HINSTANCE instance = ::GetModuleHandleW(nullptr);
    const ScopedWindow console(::CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"",
        WS_OVERLAPPEDWINDOW, 20, 20, 240, 160, nullptr, nullptr, instance, nullptr));
    const ScopedWindow properties(::CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"",
        WS_POPUP | WS_CAPTION, 30, 30, 160, 80, console.Get(), nullptr, instance, nullptr));
    const ScopedWindow editor(::CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE, 5, 5, 100, 20, properties.Get(), nullptr, instance, nullptr));
    const ScopedWindow unrelated(::CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"",
        WS_OVERLAPPEDWINDOW, 80, 80, 100, 80, nullptr, nullptr, instance, nullptr));
    QIQI_TEST_CHECK(console && properties && editor && unrelated);
    ::ShowWindow(console.Get(), SW_SHOWNOACTIVATE);
    ::ShowWindow(properties.Get(), SW_SHOWNOACTIVATE);
    ::ShowWindow(unrelated.Get(), SW_SHOWNOACTIVATE);
    ::EnableWindow(console.Get(), FALSE);
    const auto owners = ResolveMmcPopupOwners(editor.Get(), unrelated.Get(), unrelated.Get());
    QIQI_TEST_CHECK(owners.toolbar == console.Get() && owners.menu == properties.Get());
    const auto disabled = ResolveMmcPopupOwners(console.Get(), unrelated.Get(), unrelated.Get());
    QIQI_TEST_CHECK(disabled.toolbar == console.Get() && !disabled.menu);
    ::ShowWindow(properties.Get(), SW_HIDE);
    const auto hidden_context = ResolveMmcPopupOwners(editor.Get(), unrelated.Get(), unrelated.Get());
    QIQI_TEST_CHECK(hidden_context.toolbar == unrelated.Get() && hidden_context.menu == unrelated.Get());
    ::ShowWindow(properties.Get(), SW_SHOWNOACTIVATE);
    const auto no_context = ResolveMmcPopupOwners(nullptr, properties.Get(), unrelated.Get());
    QIQI_TEST_CHECK(no_context.toolbar == console.Get() && no_context.menu == properties.Get());

    {
        const service_cases::ServiceFlowTestFixture fixture;
        const auto service = MakeComObject<QiQiTextService>(instance);
        const auto manager = MakeComObject<MockTfThreadMgr>();
        const auto document = MakeComObject<MockTfDocumentMgr>();
        const auto context = document->CreateTestContext();
        context->view_->hwnd_ = editor.Get();
        QIQI_TEST_CHECK(document->Push(context.Get()) == S_OK);
        manager->focused_document_ = document;
        QIQI_TEST_CHECK(service->Activate(manager.Get(), 1) == S_OK);
        const auto deactivate = gsl::finally([&]() noexcept {
            QIQI_TEST_CHECK_CLEANUP(service->Deactivate() == S_OK);
        });
        service->is_mmc_host_ = true;
        manager->thread_has_focus_ = TRUE;
        HWND toolbar_owner = nullptr;
        QIQI_TEST_CHECK(service->CanShowStatusBar(toolbar_owner, properties.Get()) && toolbar_owner == console.Get());
        QIQI_TEST_CHECK(service->GetLangBarMenuOwner() == properties.Get());
        manager->thread_has_focus_ = FALSE;
        service->config_.show_status_bar = true;
        service->RefreshStatusBarAfterFocusChange(true, console.Get());
        const HWND toolbar = service->status_bar_->WindowHandle();
        QIQI_TEST_CHECK(::IsWindowVisible(toolbar) && ::GetWindow(toolbar, GW_OWNER) == console.Get());
        service->RefreshStatusBarAfterFocusChange(false, properties.Get());
        QIQI_TEST_CHECK(service->status_bar_->WindowHandle() == toolbar && ::IsWindowVisible(toolbar));
        service->RefreshStatusBarAfterFocusChange(false, nullptr);
        QIQI_TEST_CHECK(!::IsWindowVisible(toolbar));
        service->RefreshStatusBarAfterFocusChange(true, properties.Get());
        QIQI_TEST_CHECK(service->status_bar_->WindowHandle() == toolbar && ::IsWindowVisible(toolbar));
        context->view_->get_wnd_result_ = E_ACCESSDENIED;
        const auto lookup = service->GetFocusedContextWindow();
        QIQI_TEST_CHECK(!lookup.window && lookup.stage == "GetWnd" && lookup.result == E_ACCESSDENIED);
    }

    StatusBarUI bar(instance);
    unsigned int sync_count = 0;
    const auto dispatch = [&](LangBarMenuId id) {
        QIQI_TEST_CHECK(id == LangBarMenuId::SyncMenuState);
        ++sync_count;
        return true;
    };
    auto button = MakeComObject<LangBarButton>(dispatch,
        [&] { return owners.menu; }, LangBarButton::PopupMode::Native);
    bar.SetContextMenuCallback([&](const LangBarState& state, POINT point) {
        QIQI_TEST_CHECK(!button);
        QIQI_TEST_CHECK(ShowImeContextMenu(state, point, false, dispatch,
            [&] { return NativeMenuTarget{.owner = owners.menu, .follow_owner_monitor = true}; }) == S_OK);
    });
    HMONITOR other_monitor = nullptr;
    const HMONITOR console_monitor = ::MonitorFromWindow(console.Get(), MONITOR_DEFAULTTONEAREST);
    POINT other_center{};
    {
        const ScopedThreadDpiAwareness physical(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        QIQI_TEST_CHECK(physical.Result() == S_OK);
        struct MonitorSearch {
            HMONITOR source;
            HMONITOR other = nullptr;
        } search{console_monitor};
        QIQI_TEST_CHECK(::EnumDisplayMonitors(nullptr, nullptr,
            [](HMONITOR monitor, HDC, LPRECT, LPARAM data) noexcept -> BOOL {
                auto& query = *reinterpret_cast<MonitorSearch*>(data);
                if (monitor != query.source && !query.other) query.other = monitor;
                return TRUE;
            }, reinterpret_cast<LPARAM>(&search)));
        other_monitor = search.other;
        if (other_monitor) {
            RECT work{};
            QIQI_TEST_CHECK(ReadMonitorWorkArea(other_monitor, work) == S_OK);
            other_center = {work.left + (work.right - work.left) / 2, work.top + (work.bottom - work.top) / 2};
            QIQI_TEST_CHECK(::SetWindowPos(properties.Get(), nullptr, other_center.x, other_center.y, 0, 0,
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE));
            QIQI_TEST_CHECK(::MonitorFromWindow(properties.Get(), MONITOR_DEFAULTTONULL) == other_monitor);
        }
    }
    const ScopedThreadDpiAwareness mixed_dpi(DPI_AWARENESS_CONTEXT_UNAWARE);
    QIQI_TEST_CHECK(mixed_dpi.Result() == S_OK);
    const auto original_context = ::GetThreadDpiAwarenessContext();
    bar.SetPosition({(std::numeric_limits<LONG>::min)() / 2, (std::numeric_limits<LONG>::min)() / 2});
    if (other_monitor) {
        const ScopedThreadDpiAwareness physical(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        QIQI_TEST_CHECK(physical.Result() == S_OK);
        bar.SetPosition(other_center);
    }
    bar.Show(true, owners.toolbar);
    QIQI_TEST_CHECK(::AreDpiAwarenessContextsEqual(::GetThreadDpiAwarenessContext(), original_context));
    QIQI_TEST_CHECK(::IsWindowVisible(bar.WindowHandle()) &&
        ::GetWindow(bar.WindowHandle(), GW_OWNER) == console.Get());
    QIQI_TEST_CHECK(::AreDpiAwarenessContextsEqual(
        ::GetWindowDpiAwarenessContext(bar.WindowHandle()), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));
    QIQI_TEST_CHECK(bar.CurrentDpi() == ::GetDpiForWindow(bar.WindowHandle()));
    const auto verify_bar_monitor = [&](HMONITOR monitor) {
        const ScopedThreadDpiAwareness physical(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        QIQI_TEST_CHECK(physical.Result() == S_OK);
        RECT work{};
        QIQI_TEST_CHECK(ReadMonitorWorkArea(monitor, work) == S_OK);
        RECT bar_bounds{};
        QIQI_TEST_CHECK(::GetWindowRect(bar.WindowHandle(), &bar_bounds));
        QIQI_TEST_CHECK(bar_bounds.left >= work.left && bar_bounds.right <= work.right &&
            bar_bounds.top >= work.top && bar_bounds.bottom <= work.bottom);
        QIQI_TEST_CHECK(bar_bounds.right < work.right && bar_bounds.bottom < work.bottom);
        QIQI_TEST_CHECK(bar.CurrentDpi() == ::GetDpiForWindow(bar.WindowHandle()));
    };
    verify_bar_monitor(console_monitor);
    for (const bool from_tray : {true, false}) {
        static thread_local bool native_menu_seen = false;
        static thread_local bool per_monitor_context = false;
        static thread_local bool correct_menu_monitor = false;
        static thread_local HMONITOR expected_menu_monitor = nullptr;
        native_menu_seen = false;
        per_monitor_context = false;
        correct_menu_monitor = false;
        expected_menu_monitor = ::MonitorFromWindow(properties.Get(), MONITOR_DEFAULTTONEAREST);
        const UINT_PTR timer = ::SetTimer(nullptr, 0, 20, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
            ::KillTimer(nullptr, id);
            if (const HWND themed = FindQuickSettingsMenu()) {
                ::SendMessageW(themed, WM_CLOSE, 0, 0);
                return;
            }
            GUITHREADINFO info{.cbSize = sizeof(info)};
            native_menu_seen = ::GetGUIThreadInfo(::GetCurrentThreadId(), &info) &&
                (info.flags & GUI_POPUPMENUMODE) != 0;
            if (const HWND popup = FindThreadWindowByClass(L"#32768")) {
                per_monitor_context = ::AreDpiAwarenessContextsEqual(
                    ::GetWindowDpiAwarenessContext(popup), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                correct_menu_monitor = ::MonitorFromWindow(popup, MONITOR_DEFAULTTONULL) == expected_menu_monitor;
            }
            ::EndMenu();
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto stop_timer = gsl::finally([timer]() noexcept { ::KillTimer(nullptr, timer); });
        if (from_tray) {
            QIQI_TEST_CHECK(button->OnClick(TF_LBI_CLK_RIGHT, POINT{200, 200}, nullptr) == S_OK);
            button.Reset();
        } else {
            ::SendMessageW(bar.WindowHandle(), WM_RBUTTONUP, 0, MAKELPARAM(25, 15));
        }
        QIQI_TEST_CHECK(native_menu_seen && !FindQuickSettingsMenu());
        QIQI_TEST_CHECK(per_monitor_context && correct_menu_monitor);
        QIQI_TEST_CHECK(::AreDpiAwarenessContextsEqual(::GetThreadDpiAwarenessContext(), original_context));
    }
    QIQI_TEST_CHECK(sync_count == 2);
    if (other_monitor) {
        const ScopedThreadDpiAwareness physical(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        QIQI_TEST_CHECK(physical.Result() == S_OK);
        RECT original{};
        QIQI_TEST_CHECK(::GetWindowRect(console.Get(), &original));
        const auto move_console = [&](LONG x, LONG y) {
            QIQI_TEST_CHECK(::SetWindowPos(console.Get(), nullptr, x, y, 0, 0,
                SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOOWNERZORDER));
        };
        const HWND toolbar = bar.WindowHandle();
        move_console(other_center.x, other_center.y);
        QIQI_TEST_CHECK(bar.WindowHandle() == toolbar);
        verify_bar_monitor(other_monitor);
        move_console(original.left, original.top);
        verify_bar_monitor(console_monitor);
    }
    ::EnableWindow(console.Get(), TRUE);

    struct CloseProbe {
        gsl::not_null<StatusBarUI*> bar;
        HWND properties;
        int dispatched = 0;
    } probe{gsl::not_null<StatusBarUI*>(&bar), properties.Get()};
    const SUBCLASSPROC observe_close = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                         UINT_PTR /*id*/, DWORD_PTR data) noexcept -> LRESULT {
        if (msg == WM_CLOSE || (msg == WM_SYSCOMMAND && (wp & 0xfff0u) == SC_CLOSE)) {
            auto& state = *reinterpret_cast<CloseProbe*>(data);
            ++state.dispatched;
            QIQI_TEST_CHECK(!state.bar->WindowHandle() && !state.bar->TooltipWindowHandle());
            state.bar->Show(true, hwnd);
            QIQI_TEST_CHECK(!state.bar->WindowHandle());
            if (::IsWindow(state.properties)) return 0;
        }
        return ::DefSubclassProc(hwnd, msg, wp, lp);
    };
    QIQI_TEST_CHECK(bar.DestroyBarWindow());
    QIQI_TEST_CHECK(::SetWindowSubclass(console.Get(), observe_close, 1, reinterpret_cast<DWORD_PTR>(&probe)));
    const auto remove_observer = gsl::finally([&]() noexcept {
        if (::IsWindow(console.Get())) ::RemoveWindowSubclass(console.Get(), observe_close, 1);
    });
    StatusBarUI second_bar(instance);
    second_bar.Show(true, console.Get());
    QIQI_TEST_CHECK(second_bar.WindowHandle());
    const SUBCLASSPROC check_nested_close = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                              UINT_PTR /*id*/, DWORD_PTR data) noexcept -> LRESULT {
        const LRESULT result = ::DefSubclassProc(hwnd, msg, wp, lp);
        if (msg == WM_SYSCOMMAND && (wp & 0xfff0u) == SC_CLOSE) {
            auto& primary_bar = *reinterpret_cast<StatusBarUI*>(data);
            primary_bar.Show(true, hwnd);
            QIQI_TEST_CHECK(!primary_bar.WindowHandle());
        }
        return result;
    };
    QIQI_TEST_CHECK(::SetWindowSubclass(console.Get(), check_nested_close, 1,
        reinterpret_cast<DWORD_PTR>(&bar)));
    const auto remove_nested_check = gsl::finally([&]() noexcept {
        if (::IsWindow(console.Get())) ::RemoveWindowSubclass(console.Get(), check_nested_close, 1);
    });
    bar.Show(true, console.Get());
    const int button_x = ScalePxByDpi(StatusBarUI::kButtonsOffset + 1, bar.CurrentDpi());
    ::SendMessageW(bar.WindowHandle(), WM_MOUSEMOVE, 0, MAKELPARAM(button_x, 1));
    QIQI_TEST_CHECK(bar.TooltipWindowHandle());
    ScopedWindow other_properties(::CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"",
        WS_POPUP | WS_CAPTION, 30, 30, 160, 80, console.Get(), nullptr, instance, nullptr));
    QIQI_TEST_CHECK(other_properties);
    const HWND toolbar = bar.WindowHandle();
    const HWND closed_properties = other_properties.Detach();
    ::SendMessageW(closed_properties, WM_CLOSE, 0, 0);
    QIQI_TEST_CHECK(!::IsWindow(closed_properties));
    QIQI_TEST_CHECK(bar.WindowHandle() == toolbar && ::IsWindowVisible(toolbar));
    ::SendMessageW(console.Get(), WM_SYSCOMMAND, SC_CLOSE, 0);
    QIQI_TEST_CHECK(probe.dispatched == 1 && ::IsWindow(console.Get()) && ::IsWindow(properties.Get()));
    QIQI_TEST_CHECK(!second_bar.WindowHandle());
    QIQI_TEST_CHECK(::DestroyWindow(properties.Get()));
    bar.Show(true, console.Get());
    QIQI_TEST_CHECK(::IsWindowVisible(bar.WindowHandle()));
    ::SendMessageW(console.Get(), WM_CLOSE, 0, 0);
    QIQI_TEST_CHECK(probe.dispatched == 2 && !::IsWindow(console.Get()) && !bar.WindowHandle());
}

} // namespace qiqi::test
