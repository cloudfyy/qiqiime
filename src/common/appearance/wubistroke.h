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

inline constexpr size_t kMaxStrokes = 64;
inline constexpr float kGlyphExtent = 1024.0f;
inline constexpr float kGlyphBaseline = 900.0f;
enum class PathCommand { Move, Line, Quadratic, Cubic, Close };

struct PathSegment {
    PathCommand command;
    std::array<D2D1_POINT_2F, 3> points{};
};

using StrokeOutline = std::vector<PathSegment>;

D2D1_MATRIX_3X2_F GlyphTransform(float width, float height, float inset) noexcept;
COLORREF RootColor(size_t index) noexcept;
void DrawStrokeOutline(ID2D1RenderTarget& target, ID2D1Geometry& shape, ID2D1SolidColorBrush& brush,
    D2D1_COLOR_F background, D2D1_COLOR_F ink, float scale, float width) noexcept;
HRESULT ParseStrokePath(std::string_view input, StrokeOutline& output);
HRESULT CreateStrokeGeometry(ID2D1Factory& factory, std::span<const PathSegment> path,
    Microsoft::WRL::ComPtr<ID2D1PathGeometry>& output) noexcept;

} // namespace qiqi::wubi_annotation
