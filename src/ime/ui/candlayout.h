// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/ui/dpi.h"

#include <gsl/gsl>
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <tuple>

namespace qiqi::detail {

constexpr bool HasCandidateLayoutArea(const RECT& area) noexcept {
    return area.right > area.left && area.bottom > area.top;
}

struct CandidateLayoutRegions final {
    std::array<RECT, 4> areas{};
    size_t count = 0;
};

constexpr CandidateLayoutRegions SubtractCandidateOcclusion(
    const RECT& work_area, const std::optional<RECT>& occlusion) noexcept {
    CandidateLayoutRegions result;
    if (!HasCandidateLayoutArea(work_area)) return result;
    const auto append = [&result](const RECT& area) constexpr {
        if (!HasCandidateLayoutArea(area)) return;
        gsl::at(result.areas, result.count) = area;
        ++result.count;
    };
    if (!occlusion) {
        append(work_area);
        return result;
    }
    const RECT blocked{
        std::max(work_area.left, occlusion->left),
        std::max(work_area.top, occlusion->top),
        std::min(work_area.right, occlusion->right),
        std::min(work_area.bottom, occlusion->bottom)};
    if (!HasCandidateLayoutArea(blocked)) {
        append(work_area);
        return result;
    }
    append({work_area.left, work_area.top, work_area.right, blocked.top});
    append({work_area.left, work_area.top, blocked.left, work_area.bottom});
    append({blocked.right, work_area.top, work_area.right, work_area.bottom});
    append({work_area.left, blocked.bottom, work_area.right, work_area.bottom});
    return result;
}

struct CandidateLayoutRegionChoice final {
    RECT area{};
    bool valid = false;
};

constexpr CandidateLayoutRegionChoice SelectCandidateLayoutRegion(
    const CandidateLayoutRegions& regions, const RECT& caret,
    int width, int height, int below_gap) noexcept {
    CandidateLayoutRegionChoice best;
    std::tuple<int64_t, int64_t, int64_t, int64_t, int64_t> best_score{
        INT64_MAX, INT64_MAX, INT64_MAX, INT64_MAX, INT64_MAX};
    for (size_t index = 0; index < regions.count; ++index) {
        const RECT& area = gsl::at(regions.areas, index);
        const int64_t area_width =
            gsl::narrow_cast<int64_t>(area.right) - gsl::narrow_cast<int64_t>(area.left);
        const int64_t area_height =
            gsl::narrow_cast<int64_t>(area.bottom) - gsl::narrow_cast<int64_t>(area.top);
        const POINT below{caret.left, caret.bottom + below_gap};
        const POINT above{caret.left, caret.top - height - below_gap};
        const auto fits_vertically = [height](const RECT& region, POINT point) constexpr {
            const int64_t bottom =
                gsl::narrow_cast<int64_t>(point.y) + gsl::narrow_cast<int64_t>(height);
            return point.y >= region.top && bottom <= region.bottom;
        };
        const bool below_fits = fits_vertically(area, below);
        const bool above_fits = fits_vertically(area, above);
        const int64_t orientation = below_fits ? 0 : (above_fits ? 1 : 2);
        const POINT preferred = below_fits || !above_fits ? below : above;
        const POINT clamped = ClampPointToWorkArea(preferred, width, height, area);
        const int64_t displacement =
            std::abs(gsl::narrow_cast<int64_t>(clamped.x) - gsl::narrow_cast<int64_t>(preferred.x)) +
            std::abs(gsl::narrow_cast<int64_t>(clamped.y) - gsl::narrow_cast<int64_t>(preferred.y));
        const int64_t missing_width =
            std::max<int64_t>(0, gsl::narrow_cast<int64_t>(width) - area_width);
        const int64_t missing_height =
            std::max<int64_t>(0, gsl::narrow_cast<int64_t>(height) - area_height);
        const auto score = std::tuple{
            orientation, missing_height, missing_width, displacement,
            -(area_width + area_height)};
        if (!best.valid || score < best_score) {
            best_score = score;
            best = {.area = area, .valid = true};
        }
    }
    return best;
}

constexpr POINT PositionCandidateInLayoutRegion(
    const RECT& region, const RECT& caret, int width, int height, int below_gap) noexcept {
    POINT position{caret.left, caret.bottom + below_gap};
    if (gsl::narrow_cast<int64_t>(position.y) + gsl::narrow_cast<int64_t>(height) > region.bottom) {
        position.y = caret.top - height - below_gap;
    }
    return ClampPointToWorkArea(position, width, height, region);
}

} // namespace qiqi::detail
