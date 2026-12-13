// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

namespace qiqi::broker::diag {

HRESULT Initialize(const char* process_name) noexcept;
void Shutdown() noexcept;

} // namespace qiqi::broker::diag
