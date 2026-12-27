// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/ui/skinui.h"

namespace qiqi {

ImeSkinAppearance ResolveImeSkinAppearance(
    const DisplayPreferences& preferences,
    const std::optional<ImeSkinSnapshot>& snapshot,
    SystemThemeSource source) noexcept {
    return ApplyImeSkinAppearance(
        ResolveDisplayAppearance(preferences, source),
        snapshot);
}

ImeSkinAppearance ApplyImeSkinAppearance(
    const DisplayAppearance& appearance,
    const std::optional<ImeSkinSnapshot>& snapshot) noexcept {
    ImeSkinAppearance result;
    result.display = appearance;
    auto& base = result.display.palette;
    result.colors.colors = {
        base.window_bg,
        base.border_color,
        base.text_accent,
        base.text_primary,
        base.text_secondary,
        base.selection_bg,
        base.selection_text,
        base.focus_color,
        base.text_primary,
        base.text_accent,
        base.text_secondary,
        base.hover_bg,
        base.text_primary};
    if (!snapshot || result.display.high_contrast) {
        return result;
    }
    result.colors = base.is_dark
        ? snapshot->palettes.dark
        : snapshot->palettes.light;
    const auto& colors = result.colors;
    base.window_bg = colors.Get(SkinColor::Background);
    base.border_color = colors.Get(SkinColor::Border);
    base.text_accent = colors.Get(SkinColor::CodeText);
    base.text_primary =
        colors.Get(SkinColor::CandidateText);
    base.text_secondary =
        colors.Get(SkinColor::SecondaryText);
    base.selection_bg =
        colors.Get(SkinColor::SelectedBackground);
    base.selection_text =
        colors.Get(SkinColor::SelectedText);
    base.focus_color =
        colors.Get(SkinColor::SelectedBorder);
    base.hover_bg =
        colors.Get(SkinColor::MenuHoverBackground);
    base.grip_dot = base.text_secondary;
    base.tooltip_bg = base.window_bg;
    base.tooltip_text = base.text_primary;
    base.surface_bg = base.window_bg;
    base.input_bg = base.window_bg;
    return result;
}

} // namespace qiqi
