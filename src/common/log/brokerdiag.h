// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <TraceLoggingProvider.h>

namespace qiqi::log::brokerdiag {

enum class ProcessRole { Desktop, Reader, Launcher };

HRESULT Initialize(TraceLoggingHProvider provider, ProcessRole role) noexcept;
void Shutdown() noexcept;

} // namespace qiqi::log::brokerdiag
