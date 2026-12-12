// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/tsf/trace.h"
#include "common/support.h"
#include "common/platform/fileutil.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/ui/dpi.h"
#include "common/ui/theme.h"
#include "ime/ui/fltbarbtn.h"

#include <windows.h>
#include <commctrl.h>
#include <oleauto.h>
#include <wrl/client.h>
#include <gsl/gsl>
#include <iostream>
#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include "ime/ui/langtest.h"

namespace qiqi::test::langbar_cases {

using Microsoft::WRL::ComPtr;

void TestQuickSettingsMenuKeyboardAndDismissal() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    for (const int dismissal : {0, 1, 2}) {
        LangBarState state{};
        int actions = 0;
        const ScopedWindow outside(::CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP,
            0, 0, 1, 1, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
        QIQI_TEST_CHECK(outside);
        static int step = 0;
        static int dismiss_mode = 0;
        static HWND outside_window = nullptr;
        step = 0;
        dismiss_mode = dismissal;
        outside_window = outside.Get();
        const UINT_PTR timer = ::SetTimer(nullptr, 0, 15, [](HWND, UINT, UINT_PTR id, DWORD) {
            const HWND menu = FindVisibleQuickSettingsMenu();
            if (!menu) return;
            const HWND focus = ::GetFocus();
            switch (step++) {
                case 0:
                    QIQI_TEST_CHECK(::GetDlgCtrlID(focus) == static_cast<int>(LangBarMenuId::ToggleChinese));
                    ::PostMessageW(focus, WM_KEYDOWN, VK_UP, 0);
                    break;
                case 1:
                    QIQI_TEST_CHECK(::GetDlgCtrlID(focus) == static_cast<int>(LangBarMenuId::OpenAbout));
                    ::PostMessageW(focus, WM_KEYDOWN, VK_DOWN, 0);
                    break;
                case 2:
                    QIQI_TEST_CHECK(::GetDlgCtrlID(focus) == static_cast<int>(LangBarMenuId::ToggleChinese));
                    ::PostMessageW(focus, WM_KEYDOWN, VK_SPACE, 0);
                    break;
                default:
                    ::KillTimer(nullptr, id);
                    if (dismiss_mode == 1) {
                        ::SendMessageW(menu, WM_ACTIVATE, WA_INACTIVE, 0);
                    } else if (dismiss_mode == 2) {
                        ::PostMessageW(outside_window, WM_LBUTTONDOWN, MK_LBUTTON, 0);
                    } else {
                        ::PostMessageW(focus, WM_KEYDOWN, VK_ESCAPE, 0);
                    }
                    break;
            }
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto cancel_timer = gsl::finally([timer]() noexcept { ::KillTimer(nullptr, timer); });
        LangBarButton::ShowSharedPopupMenu(state, POINT{200, 200}, [&](LangBarMenuId action) {
            QIQI_TEST_CHECK(action == LangBarMenuId::ToggleChinese);
            state.chinese_mode = !state.chinese_mode;
            ++actions;
        });
        QIQI_TEST_CHECK(actions == 1 && !state.chinese_mode);
        QIQI_TEST_CHECK(FindQuickSettingsMenu() == nullptr);
    }
}

void TestQuickSettingsMenuCommandValidation() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    LangBarButton::ShowSharedPopupMenu(LangBarState{}, POINT{200, 200}, {});
    QIQI_TEST_CHECK(FindQuickSettingsMenu() == nullptr);
    for (const auto action : {LangBarMenuId::OpenSettings, LangBarMenuId::OpenAbout}) {
        static LangBarMenuId closing_action{};
        closing_action = action;
        const UINT_PTR timer = ::SetTimer(nullptr, 0, 15, [](HWND, UINT, UINT_PTR id, DWORD) {
            const HWND menu = FindVisibleQuickSettingsMenu();
            if (!menu) return;
            ::KillTimer(nullptr, id);
            for (const UINT command : {0u, 0xffffu, static_cast<UINT>(LangBarMenuId::ToggleExtraDict)}) {
                ::SendMessageW(menu, WM_COMMAND, MAKEWPARAM(command, BN_CLICKED), 0);
                QIQI_TEST_CHECK(FindQuickSettingsMenu() == menu && ::IsWindowVisible(menu));
            }
            ::SendMessageW(menu, WM_COMMAND,
                           MAKEWPARAM(static_cast<UINT>(LangBarMenuId::ToggleChinese), BN_DOUBLECLICKED), 0);
            QIQI_TEST_CHECK(::IsWindowVisible(menu));
            ::SendMessageW(menu, WM_COMMAND, MAKEWPARAM(static_cast<UINT>(closing_action), BN_CLICKED), 0);
            QIQI_TEST_CHECK(!::IsWindowVisible(menu));
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto cancel_timer = gsl::finally([timer]() noexcept { ::KillTimer(nullptr, timer); });
        LangBarState state{};
        state.primary_dict = PrimaryDict::Haifeng;
        int callbacks = 0;
        LangBarButton::ShowSharedPopupMenu(state, POINT{200, 200}, [&](LangBarMenuId selected) {
            QIQI_TEST_CHECK(selected == action);
            QIQI_TEST_CHECK(FindQuickSettingsMenu() == nullptr);
            ++callbacks;
        });
        QIQI_TEST_CHECK(callbacks == 1 && state.chinese_mode);
    }
}

void TestQuickSettingsMenuFocusRestoration() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    for (const bool activate_other : {false, true}) {
        const ScopedWindow previous(::CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW,
            20, 20, 160, 100, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
        const ScopedWindow other(::CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW,
            40, 40, 160, 100, nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
        QIQI_TEST_CHECK(previous && other);
        ::ShowWindow(previous.Get(), SW_SHOW);
        if (!::SetForegroundWindow(previous.Get()) || ::GetForegroundWindow() != previous.Get()) {
            // Windows ForegroundLockTimeout prevents background CTest processes from taking foreground focus
            // while the user is actively interacting with another window; skip foreground-only assertion.
            return;
        }
        static HWND next_foreground = nullptr;
        next_foreground = activate_other ? other.Get() : nullptr;
        const UINT_PTR timer = ::SetTimer(nullptr, 0, 15, [](HWND, UINT, UINT_PTR id, DWORD) {
            const auto* menu = FindVisibleQuickSettingsMenu();
            if (!menu) return;
            ::KillTimer(nullptr, id);
            QIQI_TEST_CHECK(::GetForegroundWindow() == menu);
            if (next_foreground) {
                ::ShowWindow(next_foreground, SW_SHOW);
                ::SetForegroundWindow(next_foreground);
                QIQI_TEST_CHECK(::GetForegroundWindow() == next_foreground);
            } else {
                ::PostMessageW(::GetFocus(), WM_KEYDOWN, VK_ESCAPE, 0);
            }
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto cancel_timer = gsl::finally([timer]() noexcept { ::KillTimer(nullptr, timer); });
        LangBarButton::ShowSharedPopupMenu(LangBarState{}, POINT{200, 200}, [](LangBarMenuId) {
            QIQI_TEST_CHECK(false);
        });
        QIQI_TEST_CHECK(FindQuickSettingsMenu() == nullptr);
        const HWND expected = activate_other ? other.Get() : previous.Get();
        const HWND foreground = ::GetForegroundWindow();
        if (foreground != expected) {
            DWORD foreground_process = 0;
            if (foreground) ::GetWindowThreadProcessId(foreground, &foreground_process);
            std::cerr << "[MENU-FOCUS] activate_other=" << activate_other
                      << ", has_foreground=" << (foreground != nullptr)
                      << ", foreground_in_test_process=" << (foreground_process == ::GetCurrentProcessId())
                      << ", expected_window_valid=" << (::IsWindow(expected) != FALSE) << '\n';
        }
        QIQI_TEST_CHECK(foreground == expected);
    }
}

} // namespace qiqi::test::langbar_cases
