// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/logmonitor/capture.h"
#include "common/support/RAII.h"

#include <gsl/gsl>

#include <array>

namespace qiqi::monitor {

ULONG
QueryCapturePermissions(
    CapturePermissions&
        permissions) noexcept {
    ScopedKernelHandle token;
    if (!::OpenProcessToken(
            ::GetCurrentProcess(),
            TOKEN_QUERY,
            token.Put())) {
        return ::GetLastError();
    }
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    if (!::GetTokenInformation(
            token.Get(),
            TokenElevation,
            &elevation,
            sizeof(elevation),
            &size)) {
        return ::GetLastError();
    }
    std::array<BYTE,
               SECURITY_MAX_SID_SIZE>
        sid{};
    size = gsl::narrow_cast<DWORD>(
        sid.size());
    if (!::CreateWellKnownSid(
            WinBuiltinPerfLoggingUsersSid,
            nullptr,
            sid.data(),
            &size)) {
        return ::GetLastError();
    }
    BOOL member = FALSE;
    if (!::CheckTokenMembership(
            nullptr,
            sid.data(),
            &member)) {
        return ::GetLastError();
    }
    permissions = {
        elevation.TokenIsElevated != 0,
        member != FALSE,
    };
    return ERROR_SUCCESS;
}

} // namespace qiqi::monitor
