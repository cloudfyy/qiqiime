// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "QiQiUilessApi.h"

#include <windows.h>

#include <cstdint>
#include <cwctype>
#include <iostream>
#include <string_view>
#include <tuple>

namespace {

constexpr wchar_t kLiveWindowClass[] =
    L"QiQiUilessBridgeSmokeWindow";

LRESULT CALLBACK LiveWindowProc(
    HWND window,
    UINT message,
    WPARAM wparam,
    LPARAM lparam) noexcept {
    return ::DefWindowProcW(
        window,
        message,
        wparam,
        lparam);
}

int RunApiSmoke() {
    QiQiUilessState state{};
    state.struct_size =
        sizeof(state);
    const int32_t expected =
        HRESULT_FROM_WIN32(
            ERROR_NOT_READY);
    const int32_t state_result =
        QiQiUilessGetState(
            &state);
    if (state_result !=
        expected) {
        std::cerr
            << "Unexpected uninitialized state HRESULT: 0x"
            << std::hex
            << static_cast<uint32_t>(
                   state_result)
            << '\n';
        return 1;
    }
    uint32_t required = 0;
    wchar_t buffer[1]{};
    const int32_t text_result =
        QiQiUilessGetText(
            buffer,
            1,
            &required);
    if (text_result !=
        expected) {
        std::cerr
            << "Unexpected uninitialized text HRESULT: 0x"
            << std::hex
            << static_cast<uint32_t>(
                   text_result)
            << '\n';
        return 1;
    }
    const int32_t shutdown_result =
        QiQiUilessShutdown();
    if (FAILED(shutdown_result)) {
        std::cerr
            << "Uninitialized shutdown failed: 0x"
            << std::hex
            << static_cast<uint32_t>(
                   shutdown_result)
            << '\n';
        return 1;
    }
    return 0;
}

int RunLiveSmoke() {
    const HINSTANCE instance =
        ::GetModuleHandleW(
            nullptr);
    WNDCLASSEXW description{
        .cbSize =
            sizeof(description),
        .lpfnWndProc =
            LiveWindowProc,
        .hInstance = instance,
        .lpszClassName =
            kLiveWindowClass};
    if (!::RegisterClassExW(
            &description)) {
        const DWORD error =
            ::GetLastError();
        if (error !=
            ERROR_CLASS_ALREADY_EXISTS) {
            std::cerr
                << "RegisterClassExW failed: "
                << error
                << '\n';
            return 1;
        }
    }
    const HWND window =
        ::CreateWindowExW(
            0,
            kLiveWindowClass,
            L"QiQi UILess bridge smoke",
            WS_OVERLAPPEDWINDOW,
            0,
            0,
            640,
            360,
            nullptr,
            nullptr,
            instance,
            nullptr);
    if (!window) {
        std::cerr
            << "CreateWindowExW failed: "
            << ::GetLastError()
            << '\n';
        return 1;
    }
    ::ShowWindow(
        window,
        SW_SHOWNORMAL);
    ::SetForegroundWindow(
        window);
    const ULONGLONG ready_at =
        ::GetTickCount64() +
        250;
    do {
        MSG message{};
        while (::PeekMessageW(
                   &message,
                   nullptr,
                   0,
                   0,
                   PM_REMOVE)) {
            ::TranslateMessage(
                &message);
            ::DispatchMessageW(
                &message);
        }
    } while (::GetTickCount64() <
                 ready_at &&
             ::MsgWaitForMultipleObjectsEx(
                 0,
                 nullptr,
                 25,
                 QS_ALLINPUT,
                 MWMO_INPUTAVAILABLE) !=
                 WAIT_FAILED);
    const int32_t initialize_result =
        QiQiUilessInitialize(
            window);
    if (FAILED(initialize_result)) {
        std::cerr
            << "Live initialization failed: 0x"
            << std::hex
            << static_cast<uint32_t>(
                   initialize_result)
            << ", stage="
            << std::dec
            << QiQiUilessGetLastStage()
            << '\n';
        std::ignore =
            ::DestroyWindow(
                window);
        return 1;
    }
    for (const wchar_t key :
         L"wq") {
        int32_t eaten = 0;
        const int32_t key_result =
            QiQiUilessProcessKeyDown(
                static_cast<uint32_t>(
                    std::towupper(
                        key)),
                1,
                &eaten);
        if (FAILED(key_result) ||
            eaten == 0) {
            std::cerr
                << "Live key failed: 0x"
                << std::hex
                << static_cast<uint32_t>(
                       key_result)
                << ", eaten="
                << eaten
                << '\n';
            std::ignore =
                QiQiUilessShutdown();
            std::ignore =
                ::DestroyWindow(
                    window);
            return 1;
        }
    }
    QiQiUilessState state{};
    state.struct_size =
        sizeof(state);
    const int32_t state_result =
        QiQiUilessGetState(
            &state);
    if (FAILED(state_result) ||
        FAILED(state.last_ui_hresult) ||
        state.candidate_visible ==
            0 ||
        state.candidate_count ==
            0 ||
        state.begin_count ==
            0 ||
        state.update_count ==
            0) {
        std::cerr
            << "Live UILess snapshot is incomplete: hr=0x"
            << std::hex
            << static_cast<uint32_t>(
                   state_result)
            << ", candidates="
            << std::dec
            << state.candidate_count
            << ", visible="
            << state
                   .candidate_visible
            << ", ui_hr=0x"
            << std::hex
            << static_cast<uint32_t>(
                   state.last_ui_hresult)
            << std::dec
            << ", begin="
            << state.begin_count
            << ", update="
            << state.update_count
            << '\n';
        std::ignore =
            QiQiUilessShutdown();
        std::ignore =
            ::DestroyWindow(
                window);
        return 1;
    }
    std::cout
        << "Live UILess bridge succeeded: candidates="
        << state.candidate_count
        << ", page="
        << state.current_page +
               1
        << "/"
        << state.page_count
        << ", begin/update="
        << state.begin_count
        << "/"
        << state.update_count
        << '\n';
    const int32_t shutdown_result =
        QiQiUilessShutdown();
    std::ignore =
        ::DestroyWindow(
            window);
    if (FAILED(shutdown_result)) {
        std::cerr
            << "Live shutdown failed: 0x"
            << std::hex
            << static_cast<uint32_t>(
                   shutdown_result)
            << '\n';
        return 1;
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 2 &&
        std::string_view(
            argv[1]) ==
            "--live") {
        return RunLiveSmoke();
    }
    if (argc != 1) {
        std::cerr
            << "Usage: QiQiUilessBridgeSmoke [--live]\n";
        return 1;
    }
    return RunApiSmoke();
}
