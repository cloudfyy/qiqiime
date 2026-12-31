// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/RAII.h"

#include <cstdio>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <string_view>

namespace qiqi::test {

inline DWORD RunLogEmitter(const std::filesystem::path& executable, std::wstring_view arguments) {
    auto command = std::format(L"\"{}\" {}", executable.native(), arguments);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!::CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        throw std::runtime_error(std::format("CreateProcessW for log emitter failed (error={})", ::GetLastError()));
    }
    const ScopedKernelHandle child(process.hProcess);
    const ScopedKernelHandle thread(process.hThread);
    const DWORD wait = ::WaitForSingleObject(child.Get(), 10'000);
    if (wait != WAIT_OBJECT_0) {
        const DWORD error = wait == WAIT_FAILED ? ::GetLastError() : ERROR_TIMEOUT;
        if (!::TerminateProcess(child.Get(), error)) {
            std::fprintf(stderr, "Log emitter termination failed (pid=%lu, error=%lu)\n",
                process.dwProcessId, ::GetLastError());
        }
        throw std::runtime_error(std::format("Waiting for log emitter failed (wait={}, error={})", wait, error));
    }
    DWORD exit = 0;
    if (!::GetExitCodeProcess(child.Get(), &exit)) {
        throw std::runtime_error(std::format("GetExitCodeProcess for log emitter failed (error={})", ::GetLastError()));
    }
    if (exit != 0) throw std::runtime_error(std::format("Log emitter failed (exit={})", exit));
    return process.dwProcessId;
}

} // namespace qiqi::test
