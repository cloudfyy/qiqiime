// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/appearance/contrast.h"

#include <windows.h>

namespace qiqi {
namespace {

std::optional<bool> high_contrast_override;

} // namespace

void SetHighContrastOverrideForTest(
    std::optional<bool> enabled) noexcept {
    high_contrast_override = enabled;
}

bool IsHighContrastEnabled() noexcept {
    if (high_contrast_override) {
        return *high_contrast_override;
    }
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof(contrast);
    return ::SystemParametersInfoW(
            SPI_GETHIGHCONTRAST,
            sizeof(contrast),
            &contrast,
            0) &&
        (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

} // namespace qiqi
