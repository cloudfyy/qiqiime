// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>

namespace qiqi {

bool IsHighContrastEnabled() noexcept;
void SetHighContrastOverrideForTest(
    std::optional<bool> enabled) noexcept;

} // namespace qiqi
