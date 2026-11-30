// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support/RAII.h"

#include <richedit.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string_view>

namespace {

constexpr wchar_t kWindowClass[] = L"QiQiImeMinGWInputHostWindow";
#ifdef _WIN64
constexpr wchar_t kWindowTitle[] = L"QiQiIME MinGW Input Test - x64 (64-bit)";
#else
constexpr wchar_t kWindowTitle[] = L"QiQiIME MinGW Input Test - x86 (32-bit)";
#endif

constexpr std::array<std::size_t, 3> kInputIndices{2, 4, 6};
constexpr int kClearId = 103;

struct ControlSpec {
    const wchar_t* class_name;
    const wchar_t* text;
    DWORD style;
    DWORD extended_style;
    int id;
};

constexpr std::array<ControlSpec, 8> kControls{{
    {L"STATIC",
     L"Select QiQiIME with Win+Space. Switch fields with Tab or a click; "
     L"switch applications with Alt+Tab.",
     SS_LEFT, 0, 200},
    {L"STATIC", L"A: Single-line EDIT", SS_LEFT, 0, 201},
    {L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 100},
    {L"STATIC", L"B: Multi-line EDIT", SS_LEFT, 0, 202},
    {L"EDIT", L"",
     WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
     WS_EX_CLIENTEDGE, 101},
    {L"STATIC", L"C: Multi-line RichEdit", SS_LEFT, 0, 203},
    {MSFTEDIT_CLASS, L"",
     WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
     WS_EX_CLIENTEDGE, 102},
    {L"BUTTON", L"Clear all", WS_TABSTOP | BS_PUSHBUTTON, 0, kClearId},
}};

void ReportFailure(const wchar_t* message, bool smoke_test) noexcept {
    const qiqi::ScopedLastErrorRestore preserve_error;
    ::OutputDebugStringW(message);
    ::OutputDebugStringW(L"\n");
    std::fwprintf(stderr, L"%ls\n", message);
    if (!smoke_test) {
        ::MessageBoxW(nullptr, message, kWindowTitle, MB_OK | MB_ICONERROR);
    }
}

void ReportWin32Failure(
    const wchar_t* operation, DWORD error, bool smoke_test) noexcept {
    const qiqi::ScopedLastErrorRestore preserve_error;
    std::array<wchar_t, 256> message{};
    std::swprintf(
        message.data(), message.size(),
        L"%ls failed (Win32 error=%lu / 0x%08lX).",
        operation, error, error);
    ReportFailure(message.data(), smoke_test);
}

class InputHost final {
public:
    InputHost(HINSTANCE instance, bool smoke_test) noexcept
        : instance_(instance), smoke_test_(smoke_test) {}

    ~InputHost() noexcept {
        window_.Reset();
        if (registered_ && !::UnregisterClassW(kWindowClass, instance_)) {
            ReportWin32Failure(L"UnregisterClassW", ::GetLastError(), smoke_test_);
        }
    }

    InputHost(const InputHost&) = delete;
    InputHost& operator=(const InputHost&) = delete;
    InputHost(InputHost&&) = delete;
    InputHost& operator=(InputHost&&) = delete;

    bool Initialize() noexcept {
        rich_edit_.Reset(::LoadLibraryExW(
            L"msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32));
        if (!rich_edit_) {
            ReportWin32Failure(
                L"LoadLibraryExW(msftedit.dll)", ::GetLastError(), smoke_test_);
            return false;
        }
        font_.Reset(::CreateFontW(
            20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI"));
        if (!font_) {
            ReportFailure(L"CreateFontW returned NULL.", smoke_test_);
            return false;
        }
        const HCURSOR cursor = ::LoadCursorW(nullptr, IDC_ARROW);
        if (!cursor) {
            ReportWin32Failure(L"LoadCursorW", ::GetLastError(), smoke_test_);
            return false;
        }
        WNDCLASSW window_class{};
        window_class.lpfnWndProc = &WindowProc;
        window_class.hInstance = instance_;
        window_class.hCursor = cursor;
        window_class.hbrBackground =
            reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        window_class.lpszClassName = kWindowClass;
        if (!::RegisterClassW(&window_class)) {
            ReportWin32Failure(L"RegisterClassW", ::GetLastError(), smoke_test_);
            return false;
        }
        registered_ = true;
        if (!::CreateWindowExW(
                WS_EX_CONTROLPARENT, kWindowClass, kWindowTitle,
                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 760, 620,
                nullptr, nullptr, instance_, this)) {
            ReportWin32Failure(L"CreateWindowExW", ::GetLastError(), smoke_test_);
            return false;
        }
        return exit_code_ == EXIT_SUCCESS;
    }

    int Run(int show_command) noexcept {
        ::ShowWindow(window_.Get(), show_command);
        if (!FocusFirstInput()) {
            return EXIT_FAILURE;
        }
        MSG message{};
        for (;;) {
            const int status = ::GetMessageW(&message, nullptr, 0, 0);
            if (status == -1) {
                ReportWin32Failure(L"GetMessageW", ::GetLastError(), smoke_test_);
                return EXIT_FAILURE;
            }
            if (status == 0) {
                return exit_code_;
            }
            if (!::IsDialogMessageW(window_.Get(), &message)) {
                ::TranslateMessage(&message);
                ::DispatchMessageW(&message);
            }
        }
    }

    bool SmokeTest() noexcept {
        constexpr std::wstring_view sample = L"QiQi \u6C49\u5B57 \U00020000";
        constexpr std::wstring_view multiline =
            L"QiQi \u6C49\u5B57 \U00020000\r\nX";
        for (const std::size_t index : kInputIndices) {
            const HWND input = children_[index];
            if (!ExpectText(input, L"", L"initially empty")) {
                return false;
            }
            for (const wchar_t character : sample) {
                ::SendMessageW(input, WM_CHAR, static_cast<WPARAM>(character), 1);
            }
            if (!ExpectText(input, sample, L"Unicode WM_CHAR input")) {
                return false;
            }
            if (index != kInputIndices.front()) {
                // RichEdit handles Return in WM_KEYDOWN; EDIT uses WM_CHAR.
                ::SendMessageW(input, WM_KEYDOWN, VK_RETURN, 0x001C0001);
                ::SendMessageW(input, WM_CHAR, L'\r', 0x001C0001);
                ::SendMessageW(
                    input, WM_KEYUP, VK_RETURN,
                    static_cast<LPARAM>(0xC01C0001U));
                ::SendMessageW(input, WM_CHAR, L'X', 1);
                if (!ExpectText(input, multiline, L"multiline Enter")) {
                    return false;
                }
            }
        }
        ::SendMessageW(
            window_.Get(), WM_COMMAND, MAKEWPARAM(kClearId, BN_CLICKED),
            reinterpret_cast<LPARAM>(children_.back()));
        for (const std::size_t index : kInputIndices) {
            if (!ExpectText(children_[index], L"", L"clearing")) {
                return false;
            }
        }
        return exit_code_ == EXIT_SUCCESS;
    }

private:
    static LRESULT CALLBACK WindowProc(
        HWND window, UINT message, WPARAM wparam, LPARAM lparam) noexcept {
        auto* host = reinterpret_cast<InputHost*>(
            ::GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            host = static_cast<InputHost*>(create->lpCreateParams);
            ::SetLastError(ERROR_SUCCESS);
            const LONG_PTR previous = ::SetWindowLongPtrW(
                window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(host));
            const DWORD error = ::GetLastError();
            if (previous == 0 && error != ERROR_SUCCESS) {
                ReportWin32Failure(L"SetWindowLongPtrW", error, host->smoke_test_);
                return FALSE;
            }
            host->window_.Reset(window);
        }
        if (!host) {
            return ::DefWindowProcW(window, message, wparam, lparam);
        }
        switch (message) {
        case WM_CREATE:
            return host->CreateControls() ? 0 : -1;
        case WM_SIZE:
            if (wparam != SIZE_MINIMIZED && host->children_.back() &&
                !host->LayoutControls()) {
                host->exit_code_ = EXIT_FAILURE;
            }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* limits = reinterpret_cast<MINMAXINFO*>(lparam);
            limits->ptMinTrackSize = POINT{640, 520};
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wparam) == kClearId && HIWORD(wparam) == BN_CLICKED) {
                host->ClearInputs();
                return 0;
            }
            break;
        case WM_DESTROY:
            ::PostQuitMessage(host->exit_code_);
            return 0;
        case WM_NCDESTROY:
            host->window_.Detach();
            break;
        default:
            break;
        }
        return ::DefWindowProcW(window, message, wparam, lparam);
    }

    bool CreateControls() noexcept {
        for (std::size_t index = 0; index < kControls.size(); ++index) {
            const auto& spec = kControls[index];
            children_[index] = ::CreateWindowExW(
                spec.extended_style, spec.class_name, spec.text,
                WS_CHILD | WS_VISIBLE | spec.style, 0, 0, 0, 0, window_.Get(),
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(spec.id)),
                instance_, nullptr);
            if (!children_[index]) {
                ReportWin32Failure(
                    L"CreateWindowExW(control)", ::GetLastError(), smoke_test_);
                return false;
            }
            ::SendMessageW(
                children_[index], WM_SETFONT,
                reinterpret_cast<WPARAM>(font_.Get()), TRUE);
        }
        return LayoutControls();
    }

    bool LayoutControls() const noexcept {
        RECT client{};
        if (!::GetClientRect(window_.Get(), &client)) {
            ReportWin32Failure(L"GetClientRect", ::GetLastError(), smoke_test_);
            return false;
        }
        const LONG right = std::max<LONG>(216, client.right - 16);
        const LONG pane = std::max<LONG>(60, (client.bottom - 260) / 2);
        const std::array<RECT, 8> bounds{{
            {16, 16, right, 56},
            {16, 68, right, 88},
            {16, 92, right, 122},
            {16, 138, right, 158},
            {16, 162, right, 162 + pane},
            {16, 174 + pane, right, 194 + pane},
            {16, 198 + pane, right, 198 + 2 * pane},
            {16, 214 + 2 * pane, 156, 242 + 2 * pane},
        }};
        for (std::size_t index = 0; index < bounds.size(); ++index) {
            const RECT& rect = bounds[index];
            if (!::MoveWindow(
                    children_[index], rect.left, rect.top,
                    rect.right - rect.left, rect.bottom - rect.top, TRUE)) {
                ReportWin32Failure(L"MoveWindow", ::GetLastError(), smoke_test_);
                return false;
            }
        }
        return true;
    }

    void ClearInputs() noexcept {
        for (const std::size_t index : kInputIndices) {
            if (!::SetWindowTextW(children_[index], L"")) {
                ReportWin32Failure(
                    L"SetWindowTextW(clear)", ::GetLastError(), smoke_test_);
                exit_code_ = EXIT_FAILURE;
                return;
            }
        }
        if (!smoke_test_ && !FocusFirstInput()) {
            exit_code_ = EXIT_FAILURE;
        }
    }

    bool FocusFirstInput() const noexcept {
        ::SetLastError(ERROR_SUCCESS);
        const HWND previous = ::SetFocus(children_[kInputIndices.front()]);
        const DWORD error = ::GetLastError();
        if (!previous && error != ERROR_SUCCESS) {
            ReportWin32Failure(L"SetFocus", error, smoke_test_);
            return false;
        }
        return true;
    }

    bool ExpectText(
        HWND input, std::wstring_view expected, const wchar_t* stage) const noexcept {
        std::array<wchar_t, 128> text{};
        ::SetLastError(ERROR_SUCCESS);
        const int length = ::GetWindowTextW(
            input, text.data(), static_cast<int>(text.size()));
        const DWORD error = ::GetLastError();
        if (length == 0 && error != ERROR_SUCCESS) {
            ReportWin32Failure(L"GetWindowTextW", error, smoke_test_);
            return false;
        }
        if (std::wstring_view(text.data(), static_cast<std::size_t>(length)) !=
            expected) {
            std::array<wchar_t, 256> message{};
            std::swprintf(
                message.data(), message.size(),
                L"Input smoke test failed (control=%d, stage=%ls, "
                L"expected_units=%zu, actual_units=%d).",
                ::GetDlgCtrlID(input), stage, expected.size(), length);
            ReportFailure(message.data(), smoke_test_);
            return false;
        }
        return true;
    }

    HINSTANCE instance_;
    bool smoke_test_;
    bool registered_ = false;
    int exit_code_ = EXIT_SUCCESS;
    qiqi::ScopedModule rich_edit_;
    qiqi::ScopedGdiHandle<HFONT> font_;
    qiqi::ScopedWindow window_;
    std::array<HWND, kControls.size()> children_{};
};

} // namespace

int WINAPI wWinMain(
    HINSTANCE instance, HINSTANCE, PWSTR command_line, int show_command) {
    const std::wstring_view arguments(command_line);
    const bool smoke_test = arguments == L"--smoke-test";
    if (!arguments.empty() && !smoke_test) {
        ReportFailure(L"Usage: QiQiImeMinGWHost[-x64|-x86].exe [--smoke-test]", false);
        return EXIT_FAILURE;
    }
    InputHost host(instance, smoke_test);
    if (!host.Initialize()) {
        return EXIT_FAILURE;
    }
    if (smoke_test) {
        return host.SmokeTest() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    return host.Run(show_command);
}
