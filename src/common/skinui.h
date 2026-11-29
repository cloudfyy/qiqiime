// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/skin.h"
#include "common/theme.h"

namespace qiqi {

struct ImeSkinAppearance {
    DisplayAppearance display;
    SkinPalette colors;
};

ImeSkinAppearance ResolveImeSkinAppearance(
    const DisplayPreferences& preferences,
    const std::optional<ImeSkinSnapshot>& snapshot,
    SystemThemeSource source =
        SystemThemeSource::App) noexcept;
ImeSkinAppearance ApplyImeSkinAppearance(
    const DisplayAppearance& appearance,
    const std::optional<ImeSkinSnapshot>& snapshot) noexcept;

} // namespace qiqi
