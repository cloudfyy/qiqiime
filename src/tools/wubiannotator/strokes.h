// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <d2d1.h>
#include <wrl/client.h>

#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace qiqi::wubi_annotation {

enum class PathCommand { Move, Line, Quadratic, Cubic, Close };

struct PathSegment {
    PathCommand command;
    std::array<D2D1_POINT_2F, 3> points{};
};

using StrokeOutline = std::vector<PathSegment>;

HRESULT ParseStrokePath(std::string_view input, StrokeOutline& output);
HRESULT CreateStrokeGeometry(ID2D1Factory& factory, std::span<const PathSegment> path,
    Microsoft::WRL::ComPtr<ID2D1PathGeometry>& output) noexcept;

} // namespace qiqi::wubi_annotation
