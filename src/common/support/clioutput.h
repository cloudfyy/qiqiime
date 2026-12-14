// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/RAII.h"
#include "common/version.h"

#include <format>
#include <gsl/gsl>
#include <new>
#include <stdexcept>
#include <string_view>

namespace qiqi {

inline HRESULT WriteConsoleOutput(std::string_view text) noexcept {
    HANDLE output = ::GetStdHandle(STD_OUTPUT_HANDLE);
    bool attached = false;
    if (!output || output == INVALID_HANDLE_VALUE) {
        if (!::AttachConsole(ATTACH_PARENT_PROCESS)) return LastErrorToHResult();
        attached = true;
        output = ::GetStdHandle(STD_OUTPUT_HANDLE);
    }
    const auto detach = gsl::finally([attached]() noexcept {
        if (attached) ::FreeConsole();
    });
    if (output == INVALID_HANDLE_VALUE) return LastErrorToHResult();
    if (!output) return HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE);
    if (text.size() > MAXDWORD) return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    const auto size = gsl::narrow_cast<DWORD>(text.size());
    DWORD written = 0;
    if (!::WriteFile(output, text.data(), size, &written, nullptr)) return LastErrorToHResult();
    return written == size ? S_OK : HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
}

inline HRESULT WriteVersionedConsoleOutput(std::string_view title, std::string_view body) noexcept {
    try {
        return WriteConsoleOutput(std::format("{} {} ({})\r\n{}", title, version::kFullVersion, version::kArch, body));
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    }
}

} // namespace qiqi
