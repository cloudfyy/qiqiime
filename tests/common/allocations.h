// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

namespace qiqi::test::allocations {

struct Snapshot {
    uint64_t count = 0;
    uint64_t bytes = 0;
    uint64_t live_bytes = 0;
    uint64_t peak_bytes = 0;
    uint64_t failures = 0;
};

bool Instrumented() noexcept;
bool SetRecording(bool enabled) noexcept;
void ResetPeak() noexcept;
Snapshot Read() noexcept;

} // namespace qiqi::test::allocations
