// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <gsl/gsl>
#include <array>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include "common/support/guids.h"

namespace qiqi::test {
// Borrowed from the TSF runner; other test executables keep stderr-only diagnostics.
inline std::ostream* retained_failure_log = nullptr;

class ScopedTestLocalAppData final {
public:
    explicit ScopedTestLocalAppData(const wchar_t* path) {
        std::array<wchar_t, 32768> previous{};
        const DWORD length = ::GetEnvironmentVariableW(L"QIQI_TEST_LOCALAPPDATA", previous.data(),
            gsl::narrow_cast<DWORD>(previous.size()));
        if (length != 0 && length < previous.size()) previous_.assign(previous.data(), length);
        if (!::SetEnvironmentVariableW(L"QIQI_TEST_LOCALAPPDATA", path)) std::abort();
    }
    ~ScopedTestLocalAppData() noexcept {
        if (!::SetEnvironmentVariableW(L"QIQI_TEST_LOCALAPPDATA",
            previous_.empty() ? nullptr : previous_.c_str())) std::abort();
    }
    ScopedTestLocalAppData(const ScopedTestLocalAppData&) = delete;
    ScopedTestLocalAppData& operator=(const ScopedTestLocalAppData&) = delete;
    ScopedTestLocalAppData(ScopedTestLocalAppData&&) = delete;
    ScopedTestLocalAppData& operator=(ScopedTestLocalAppData&&) = delete;

private:
    std::wstring previous_;
};

inline void FlushWindowSizeMessages(HWND window) noexcept {
    if (!window) return;
    MSG message{};
    while (::PeekMessageW(&message, window, WM_SIZE, WM_SIZE, PM_REMOVE)) {
        ::DispatchMessageW(&message);
    }
}

inline void WriteTestFailureLine(
    std::ostream& output, const char* file, int line, const char* expression, bool keyboard_state) {
    output << "[FAIL] " << file << ":" << line << ": " << expression;
    if (keyboard_state) {
        output << ", shift=" << ::GetKeyState(VK_SHIFT)
               << ", ctrl=" << ::GetKeyState(VK_CONTROL)
               << ", alt=" << ::GetKeyState(VK_MENU)
               << ", caps=" << ::GetKeyState(VK_CAPITAL);
    }
    output << std::endl;
}

inline void ReportTestFailure(const char* file, int line, const char* expression) {
    WriteTestFailureLine(std::cerr, file, line, expression, false);
    if (retained_failure_log) {
        WriteTestFailureLine(*retained_failure_log, file, line, expression, true);
        if (!*retained_failure_log) std::cerr << "[FAIL] Writing retained test failure log failed." << std::endl;
    }
}

inline void ReportTestCleanupFailure(const char* file, int line, const char* expression) noexcept {
    const auto fallback = [file, line, expression]() noexcept {
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", file, line, expression);
        std::fflush(stderr);
    };
    // A streambuf may throw any exception; diagnostics must still reach the assertion's abort.
    try {
        WriteTestFailureLine(std::cerr, file, line, expression, false);
        if (!std::cerr) fallback();
    } catch (...) {
        fallback();
    }
    if (!retained_failure_log) return;
    bool retained_failed = false;
    try {
        WriteTestFailureLine(*retained_failure_log, file, line, expression, true);
        retained_failed = !*retained_failure_log;
    } catch (...) {
        retained_failed = true;
    }
    if (retained_failed) {
        constexpr const char* message = "[FAIL] Writing retained test failure log failed.\n";
        const auto fallback_retained = [message]() noexcept {
            std::fputs(message, stderr);
            std::fflush(stderr);
        };
        try {
            std::cerr << message << std::flush;
            if (!std::cerr) fallback_retained();
        } catch (...) {
            fallback_retained();
        }
    }
}

[[noreturn]] inline void FailTestCleanup(const char* file, int line, const char* expression) noexcept {
    ReportTestCleanupFailure(file, line, expression);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    std::abort();
}
} // namespace qiqi::test

#define QIQI_TEST_CHECK(expr)                                                                   \
    do {                                                                                        \
        if (!(expr)) {                                                                          \
            ::qiqi::test::ReportTestFailure(__FILE__, __LINE__, #expr);                          \
            _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);                         \
            std::abort();                                                                       \
        }                                                                                       \
    } while (false)

#define QIQI_TEST_CHECK_CLEANUP(expr)                                                            \
    do {                                                                                        \
        if (!(expr)) {                                                                          \
            ::qiqi::test::FailTestCleanup(__FILE__, __LINE__, #expr);                            \
        }                                                                                       \
    } while (false)

namespace qiqi::test {

class ScopedKeyboardState final {
public:
    ScopedKeyboardState() noexcept {
        QIQI_TEST_CHECK_CLEANUP(
            ::GetKeyboardState(
                original_.data()));
    }

    ~ScopedKeyboardState() noexcept {
        QIQI_TEST_CHECK_CLEANUP(
            ::SetKeyboardState(
                original_.data()));
    }

    ScopedKeyboardState(
        const ScopedKeyboardState&) = delete;
    ScopedKeyboardState& operator=(
        const ScopedKeyboardState&) = delete;
    ScopedKeyboardState(
        ScopedKeyboardState&&) = delete;
    ScopedKeyboardState& operator=(
        ScopedKeyboardState&&) = delete;

    [[nodiscard]] const
        std::array<BYTE, 256>&
    OriginalState() const noexcept {
        return original_;
    }

    [[nodiscard]] const
        std::array<BYTE, 256>&
    CleanState() const noexcept {
        return clean_;
    }

    [[nodiscard]] bool
    Clear() noexcept {
        return ::SetKeyboardState(
                   clean_.data()) !=
            FALSE;
    }

private:
    std::array<BYTE, 256>
        original_{};
    std::array<BYTE, 256>
        clean_{};
};

struct IconGroupInspection final {
    WORD count = 0;
    WORD high_resolution_id = 0;

    [[nodiscard]] bool
    HasHighResolutionFrame()
        const noexcept {
        return high_resolution_id != 0;
    }
};

inline IconGroupInspection
InspectIconGroupResource(
    HMODULE module,
    UINT resource_id = 1) {
    const HRSRC group =
        ::FindResourceW(
            module,
            MAKEINTRESOURCEW(
                resource_id),
            RT_GROUP_ICON);
    QIQI_TEST_CHECK(group != nullptr);
    const HGLOBAL loaded =
        ::LoadResource(
            module,
            group);
    QIQI_TEST_CHECK(loaded != nullptr);
    const auto* data =
        static_cast<const BYTE*>(
            ::LockResource(
                loaded));
    QIQI_TEST_CHECK(data != nullptr);
    const std::span<const BYTE> bytes(
        data,
        gsl::narrow_cast<size_t>(
            ::SizeofResource(
                module,
                group)));
    QIQI_TEST_CHECK(
        bytes.size() >= 6);
    IconGroupInspection result;
    std::memcpy(
        &result.count,
        bytes.subspan(4, 2).data(),
        2);
    QIQI_TEST_CHECK(
        bytes.size() >=
        6 + size_t{result.count} * 14);
    for (size_t index = 0;
         index < result.count;
         ++index) {
        const auto entry =
            bytes.subspan(
                6 + index * 14,
                14);
        if (entry.front() == 0 &&
            gsl::at(entry, 1) == 0) {
            std::memcpy(
                &result.high_resolution_id,
                entry.subspan(12, 2)
                    .data(),
                2);
        }
    }
    return result;
}

template <typename Predicate>
bool PumpThreadMessagesUntil(
    Predicate predicate,
    DWORD timeout_ms = 10000,
    HWND window_filter = nullptr) {
    const ULONGLONG deadline =
        ::GetTickCount64() +
        static_cast<ULONGLONG>(timeout_ms);
    for (;;) {
        MSG message{};
        while (::PeekMessageW(
                   &message,
                   window_filter,
                   0,
                   0,
                   PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                return false;
            }
            ::TranslateMessage(&message);
            ::DispatchMessageW(&message);
            if (predicate()) {
                return true;
            }
        }
        if (predicate()) {
            return true;
        }
        if (::GetTickCount64() >= deadline) {
            return false;
        }
        ::Sleep(1);
    }
}

inline void CheckQuitMessage(WPARAM exit_code) {
    MSG message{};
    // WM_QUIT is synthesized only after higher-priority queued messages are removed.
    while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) break;
        ::TranslateMessage(&message);
        ::DispatchMessageW(&message);
    }
    QIQI_TEST_CHECK(message.message == WM_QUIT);
    QIQI_TEST_CHECK(message.wParam == exit_code);
}

inline std::wstring ControlText(HWND control) {
    QIQI_TEST_CHECK(::IsWindow(control));
    ::SetLastError(ERROR_SUCCESS);
    const int length = ::GetWindowTextLengthW(control);
    QIQI_TEST_CHECK(length != 0 || ::GetLastError() == ERROR_SUCCESS);
    std::wstring text(gsl::narrow_cast<size_t>(length) + 1, L'\0');
    ::SetLastError(ERROR_SUCCESS);
    const int copied = ::GetWindowTextW(control, text.data(), gsl::narrow_cast<int>(text.size()));
    QIQI_TEST_CHECK(copied != 0 || ::GetLastError() == ERROR_SUCCESS);
    text.resize(gsl::narrow_cast<size_t>(copied));
    return text;
}

inline HWND FindThreadWindowByClass(std::wstring_view class_name) noexcept {
    struct SearchCtx {
        std::wstring_view target;
        HWND found = nullptr;
    } ctx{class_name, nullptr};

    ::EnumThreadWindows(
        ::GetCurrentThreadId(),
        [](HWND hwnd, LPARAM param) noexcept -> BOOL {
            auto* s = reinterpret_cast<SearchCtx*>(param);
            std::array<wchar_t, 128> name{};
            ::GetClassNameW(hwnd, name.data(), gsl::narrow_cast<int>(name.size()));
            if (std::wstring_view(name.data()) == s->target) {
                s->found = hwnd;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

namespace message_box_detail {

struct MessageExpectation {
    const wchar_t* text;
    bool seen = false;
};

inline thread_local MessageExpectation* current_message = nullptr;

inline bool MessageTextMatches(HWND box) noexcept {
    if (!current_message || !current_message->text) return false;
    std::array<wchar_t, 512> text{};
    if (::GetDlgItemTextW(box, 0xFFFF, text.data(), gsl::narrow_cast<int>(text.size())) <= 0) return false;
    return std::wstring_view(text.data()) == current_message->text;
}

} // namespace message_box_detail

template <typename Action>
void WithDismissedMessage(const wchar_t* expected, Action action) {
    message_box_detail::MessageExpectation message{expected};
    auto* previous = std::exchange(message_box_detail::current_message, &message);
    const auto restore = gsl::finally([previous]() noexcept { message_box_detail::current_message = previous; });
    const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        const HWND box = FindThreadWindowByClass(kSettingsMessageWndClass);
        if (!box) {
            return;
        }
        ::KillTimer(nullptr, id);
        QIQI_TEST_CHECK(message_box_detail::MessageTextMatches(box));
        message_box_detail::current_message->seen = true;
        const HWND button = ::FindWindowExW(box, nullptr, L"Button", nullptr);
        QIQI_TEST_CHECK(button != nullptr);
        ::SendMessageW(button, BM_CLICK, 0, 0);
    });
    QIQI_TEST_CHECK(timer != 0);
    const auto cancel_timer = gsl::finally([timer]() noexcept { ::KillTimer(nullptr, timer); });
    action();
    if (!message.seen) {
        QIQI_TEST_CHECK(
            PumpThreadMessagesUntil(
                [&message] {
                    return message.seen;
                }));
    }
    QIQI_TEST_CHECK(message.seen);
}

template <typename Action>
void WithDismissedNativeMessage(const wchar_t* expected, Action action) {
    message_box_detail::MessageExpectation message{expected};
    auto* previous = std::exchange(message_box_detail::current_message, &message);
    const auto restore = gsl::finally([previous]() noexcept { message_box_detail::current_message = previous; });
    // Close native OK dialogs before activation instead of waiting for a timer.
    const HHOOK hook = ::SetWindowsHookExW(WH_CBT, [](int code, WPARAM wparam, LPARAM lparam) noexcept -> LRESULT {
        if (code == HCBT_ACTIVATE) {
            const HWND box = reinterpret_cast<HWND>(wparam);
            std::array<wchar_t, 32> name{};
            QIQI_TEST_CHECK(::GetClassNameW(box, name.data(), gsl::narrow_cast<int>(name.size())) > 0);
            if (std::wstring_view(name.data()) == L"#32770") {
                QIQI_TEST_CHECK(message_box_detail::MessageTextMatches(box));
                message_box_detail::current_message->seen = true;
                HWND button =
                    ::GetDlgItem(
                        box,
                        IDOK);
                if (!button) {
                    button =
                        ::FindWindowExW(
                            box,
                            nullptr,
                            L"Button",
                            nullptr);
                }
                QIQI_TEST_CHECK(
                    button != nullptr);
                ::SendMessageW(
                    button,
                    BM_CLICK,
                    0,
                    0);
                return 1;
            }
        }
        return ::CallNextHookEx(nullptr, code, wparam, lparam);
    }, nullptr, ::GetCurrentThreadId());
    QIQI_TEST_CHECK(hook != nullptr);
    const auto unhook = gsl::finally([hook]() noexcept { QIQI_TEST_CHECK(::UnhookWindowsHookEx(hook)); });
    action();
    if (!message.seen) {
        QIQI_TEST_CHECK(
            PumpThreadMessagesUntil(
                [&message] {
                    return message.seen;
                }));
    }
    QIQI_TEST_CHECK(message.seen);
}

// Common module test suites
void RunCommonTests();
void RunD2DControlsTests();

// IME test suites
void RunEngineDictTests();
void RunEngineInputTests();
void RunEngineModesPunctTests();

void RunLangBarMenuTests();
void RunCandidateUITests();
void RunStatusBarUITests();
void RunMmcUiTests();
void RunTsfComTests();
void RunTsfServiceTests();
void RunTsfFocusDiagnosticsScenario();
void RunTsfEtwHostScenario(const wchar_t* event_base, const wchar_t* parent_directory);
int RunTsfEtwIntegrationTests();

// Settings tool test suites
void RunSettingsDialogTests();
void RunSettingsDialogEdgeTests();
void RunSettingsVersionTests();
void RunSettingsSaveTests();
void RunSettingsMessageTests();

} // namespace qiqi::test
