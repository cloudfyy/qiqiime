// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/appearance/wubistroke.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <gsl/gsl>
#include <memory>
#include <utility>

namespace qiqi::wubi_annotation {

D2D1_MATRIX_3X2_F GlyphTransform(float width, float height, float inset) noexcept {
    const float size = std::max(1.0f, std::min(width, height) - 2.0f * inset);
    const float scale = size / kGlyphExtent;
    return D2D1::Matrix3x2F(scale, 0, 0, -scale, (width - size) / 2,
        (height - size) / 2 + kGlyphBaseline * scale);
}

COLORREF RootColor(size_t index) noexcept {
    constexpr auto colors = std::array{RGB(43, 111, 199), RGB(187, 69, 34), RGB(31, 134, 101),
        RGB(150, 73, 170), RGB(156, 108, 16), RGB(174, 62, 115), RGB(8, 125, 139),
        RGB(95, 93, 212), RGB(94, 121, 37), RGB(189, 73, 75), RGB(149, 96, 71)};
    return gsl::at(colors, index % colors.size());
}

void DrawStrokeOutline(ID2D1RenderTarget& target, ID2D1Geometry& shape, ID2D1SolidColorBrush& brush,
    D2D1_COLOR_F background, D2D1_COLOR_F ink, float scale, float width) noexcept {
    brush.SetColor(background);
    target.DrawGeometry(&shape, &brush, (width + 2.0f) / scale);
    brush.SetColor(ink);
    target.DrawGeometry(&shape, &brush, width / scale);
}

namespace {

constexpr HRESULT kInvalidPath = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);

void SkipSeparators(std::string_view& text) noexcept {
    const auto index = text.find_first_not_of(" ,\t\r\n");
    text.remove_prefix(index == std::string_view::npos ? text.size() : index);
}

bool ReadCoordinate(std::string_view& text, float& value) noexcept {
    SkipSeparators(text);
    if (text.starts_with('+')) text.remove_prefix(1);
    if (text.empty()) return false;
    const auto parsed = std::from_chars(text.data(), std::to_address(text.end()), value);
    if (parsed.ec != std::errc{} || !std::isfinite(value) || std::abs(value) > 16384.0f) return false;
    text.remove_prefix(gsl::narrow_cast<size_t>(parsed.ptr - text.data()));
    return true;
}

} // namespace

HRESULT ParseStrokePath(std::string_view input, StrokeOutline& output) {
    StrokeOutline parsed;
    char verb = '\0';
    D2D1_POINT_2F current{};
    D2D1_POINT_2F first{};
    bool figure = false;
    bool has_segment = false;
    while (true) {
        SkipSeparators(input);
        if (input.empty()) break;
        const char head = input.front();
        if ((head >= 'A' && head <= 'Z') || (head >= 'a' && head <= 'z')) {
            verb = head;
            input.remove_prefix(1);
        }
        const bool relative = verb >= 'a' && verb <= 'z';
        const char command = relative ? gsl::narrow_cast<char>(verb - 'a' + 'A') : verb;
        const auto point = [&](D2D1_POINT_2F& out) noexcept {
            if (!ReadCoordinate(input, out.x) || !ReadCoordinate(input, out.y)) return false;
            if (relative) {
                out.x += current.x;
                out.y += current.y;
            }
            return std::abs(out.x) <= 16384.0f && std::abs(out.y) <= 16384.0f;
        };
        PathSegment segment{PathCommand::Line};
        auto& [a, b, c] = segment.points;
        switch (command) {
        case 'M':
            if (figure || !point(a)) return kInvalidPath;
            segment.command = PathCommand::Move;
            first = current = a;
            verb = relative ? 'l' : 'L';
            figure = true;
            has_segment = false;
            break;
        case 'L':
            if (!figure || !point(a)) return kInvalidPath;
            current = a;
            has_segment = true;
            break;
        case 'H':
        case 'V': {
            if (!figure) return kInvalidPath;
            a = current;
            float value = 0;
            if (!ReadCoordinate(input, value)) return kInvalidPath;
            float& coordinate = command == 'H' ? a.x : a.y;
            coordinate = relative ? coordinate + value : value;
            if (std::abs(coordinate) > 16384.0f) return kInvalidPath;
            current = a;
            has_segment = true;
            break;
        }
        case 'Q':
            if (!figure || !point(a) || !point(b)) return kInvalidPath;
            segment.command = PathCommand::Quadratic;
            current = b;
            has_segment = true;
            break;
        case 'C':
            if (!figure || !point(a) || !point(b) || !point(c)) return kInvalidPath;
            segment.command = PathCommand::Cubic;
            current = c;
            has_segment = true;
            break;
        case 'Z':
            if (!figure || !has_segment) return kInvalidPath;
            segment.command = PathCommand::Close;
            current = first;
            figure = false;
            verb = '\0';
            break;
        default:
            return kInvalidPath;
        }
        parsed.push_back(segment);
    }
    if (figure || parsed.empty()) return kInvalidPath;
    output = std::move(parsed);
    return S_OK;
}

HRESULT CreateStrokeGeometry(ID2D1Factory& factory, std::span<const PathSegment> path,
    Microsoft::WRL::ComPtr<ID2D1PathGeometry>& output) noexcept {
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
    HRESULT hr = factory.CreatePathGeometry(geometry.GetAddressOf());
    if (FAILED(hr)) return hr;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    hr = geometry->Open(sink.GetAddressOf());
    if (FAILED(hr)) return hr;
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    for (const auto& segment : path) {
        const auto& [a, b, c] = segment.points;
        switch (segment.command) {
        case PathCommand::Move: sink->BeginFigure(a, D2D1_FIGURE_BEGIN_FILLED); break;
        case PathCommand::Line: sink->AddLine(a); break;
        case PathCommand::Quadratic: sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(a, b)); break;
        case PathCommand::Cubic: sink->AddBezier(D2D1::BezierSegment(a, b, c)); break;
        case PathCommand::Close: sink->EndFigure(D2D1_FIGURE_END_CLOSED); break;
        }
    }
    hr = sink->Close();
    if (FAILED(hr)) return hr;
    output = std::move(geometry);
    return S_OK;
}

} // namespace qiqi::wubi_annotation
