// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/RAII.h"

namespace qiqi::test {

ScopedKernelHandle CaptureLpacTestToken(const wchar_t* capability = nullptr);

} // namespace qiqi::test
