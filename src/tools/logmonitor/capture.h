// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

namespace qiqi::monitor {

struct CapturePermissions {
    bool elevated = false;
    bool performance_log_user = false;
};

ULONG
QueryCapturePermissions(
    CapturePermissions&
        permissions) noexcept;

} // namespace qiqi::monitor
