// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/canvas.h"
#include "common/support/comobj.h"

#include <algorithm>
#include <cmath>
#include <gsl/gsl>
#include <utility>

namespace qiqi::wubi_annotation {
namespace {

constexpr float kGlyphExtent = 1024.0f;
constexpr float kGlyphBaseline = 900.0f;

float SegmentLength(D2D1_POINT_2F a, D2D1_POINT_2F b) noexcept {
    return std::hypot(b.x - a.x, b.y - a.y);
}

} // namespace

D2D1_MATRIX_3X2_F Canvas::Transform(const RECT& bounds) noexcept {
    const float width = gsl::narrow_cast<float>(bounds.right - bounds.left);
    const float height = gsl::narrow_cast<float>(bounds.bottom - bounds.top);
    const float size = std::max(1.0f, std::min(width, height) - 16.0f);
    const float scale = size / kGlyphExtent;
    return D2D1::Matrix3x2F(scale, 0, 0, -scale, (width - size) / 2,
        (height - size) / 2 + kGlyphBaseline * scale);
}

void Canvas::ResetResources() noexcept {
    paths_.clear();
    ResetComPtrNoThrow(layer_);
    rounded_.Reset();
    brush_.Reset();
    target_.Reset();
    text_factory_.Reset();
    factory_.Reset();
}

HRESULT Canvas::EnsureResources() {
    if (!brush_) {
        ResetResources();
        if (!CreateD2DDcTargetAndDWrite(factory_, text_factory_, target_)) return E_FAIL;
        const HRESULT solid = target_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), brush_.Put());
        if (FAILED(solid)) return solid;
        const auto properties = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
        const HRESULT style = factory_->CreateStrokeStyle(properties, nullptr, 0, rounded_.Put());
        if (FAILED(style)) {
            ResetResources();
            return style;
        }
        const HRESULT mask = target_->CreateLayer(nullptr, layer_.GetAddressOf());
        if (FAILED(mask)) {
            ResetResources();
            return mask;
        }
    }
    if (!glyph_ || paths_.size() == glyph_->paths.size()) return S_OK;
    std::vector<Microsoft::WRL::ComPtr<ID2D1PathGeometry>> paths;
    paths.reserve(glyph_->paths.size());
    for (const auto& stroke : glyph_->paths) {
        const HRESULT hr = CreateStrokeGeometry(*factory_.Get(), stroke, paths.emplace_back());
        if (FAILED(hr)) return hr;
    }
    paths_ = std::move(paths);
    return S_OK;
}

HRESULT Canvas::SetGlyph(std::shared_ptr<const Glyph> glyph) {
    if (glyph_ != glyph) {
        glyph_ = std::move(glyph);
        paths_.clear();
    }
    return glyph_ ? EnsureResources() : S_OK;
}

void Canvas::DrawWriting(WritingStroke stroke) noexcept {
    auto* const shape = gsl::at(paths_, stroke.index).Get();
    const auto& points = gsl::at(glyph_->medians, stroke.index);
    float length = 0;
    for (size_t i = 1; i < points.size(); ++i) length += SegmentLength(gsl::at(points, i - 1), gsl::at(points, i));
    brush_->SetColor(ColorRefToD2DColor(::GetSysColor(COLOR_WINDOWTEXT)));
    if (length <= 0.0f) {
        target_->FillGeometry(shape, brush_.Get());
        return;
    }
    target_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape), layer_.Get());
    const auto pop = gsl::finally([this]() noexcept { target_->PopLayer(); });
    float remaining = std::clamp(stroke.progress, 0.0f, 1.0f) * length;
    for (size_t i = 1; i < points.size() && remaining > 0.0f; ++i) {
        const auto start = gsl::at(points, i - 1);
        const auto end = gsl::at(points, i);
        const float segment = SegmentLength(start, end);
        if (segment == 0.0f) continue;
        const float ratio = std::min(1.0f, remaining / segment);
        const auto visible = D2D1::Point2F(start.x + (end.x - start.x) * ratio, start.y + (end.y - start.y) * ratio);
        target_->DrawLine(start, visible, brush_.Get(), 200.0f, rounded_.Get());
        remaining -= segment;
    }
}

HRESULT Canvas::Draw(HDC dc, const RECT& bounds, std::span<const COLORREF> colors,
    std::optional<WritingStroke> writing, std::optional<size_t> recent_stroke) {
    if (bounds.right <= bounds.left || bounds.bottom <= bounds.top) return S_OK;
    const HRESULT ready = EnsureResources();
    if (FAILED(ready)) return ready;
    HRESULT end = S_OK;
    {
        const ScopedD2DDcDraw drawing(target_.Get(), dc, bounds, &end);
        if (!drawing) return E_FAIL;
        target_->SetTransform(D2D1::Matrix3x2F::Identity());
        target_->Clear(ColorRefToD2DColor(::GetSysColor(COLOR_WINDOW)));
        const auto transform = Transform(bounds);
        target_->SetTransform(transform);
        brush_->SetColor(ColorRefToD2DColor(::GetSysColor(COLOR_3DSHADOW)));
        target_->DrawRectangle(D2D1::RectF(1, kGlyphBaseline - kGlyphExtent, kGlyphExtent - 1, kGlyphBaseline),
            brush_.Get(), 2.0f);
        target_->DrawLine(D2D1::Point2F(512, kGlyphBaseline - kGlyphExtent), D2D1::Point2F(512, kGlyphBaseline),
            brush_.Get(), 1.0f);
        target_->DrawLine(D2D1::Point2F(0, 388), D2D1::Point2F(kGlyphExtent, 388), brush_.Get(), 1.0f);
        for (size_t i = 0; i < paths_.size(); ++i) {
            brush_->SetColor(ColorRefToD2DColor(gsl::at(colors, i)));
            target_->FillGeometry(gsl::at(paths_, i).Get(), brush_.Get());
        }
        if (writing && writing->index < paths_.size()) {
            DrawWriting(*writing);
        } else if (recent_stroke && *recent_stroke < paths_.size()) {
            auto* const path = gsl::at(paths_, *recent_stroke).Get();
            brush_->SetColor(ColorRefToD2DColor(::GetSysColor(COLOR_WINDOW)));
            target_->DrawGeometry(path, brush_.Get(), 4.0f / transform._11);
            brush_->SetColor(ColorRefToD2DColor(::GetSysColor(COLOR_WINDOWTEXT)));
            target_->DrawGeometry(path, brush_.Get(), 2.0f / transform._11);
        }
        target_->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    if (end == D2DERR_RECREATE_TARGET) ResetResources();
    return end;
}

HRESULT Canvas::HitTest(const RECT& bounds, POINT point, unsigned& stroke) const noexcept {
    const auto transform = Transform(bounds);
    const auto location = D2D1::Point2F(gsl::narrow_cast<float>(point.x), gsl::narrow_cast<float>(point.y));
    for (size_t i = paths_.size(); i > 0; --i) {
        BOOL contains = FALSE;
        const HRESULT hr = gsl::at(paths_, i - 1)->FillContainsPoint(
            location, &transform, D2D1_DEFAULT_FLATTENING_TOLERANCE, &contains);
        if (FAILED(hr)) return hr;
        if (contains) {
            stroke = gsl::narrow_cast<unsigned>(i);
            return S_OK;
        }
    }
    return S_FALSE;
}

} // namespace qiqi::wubi_annotation
