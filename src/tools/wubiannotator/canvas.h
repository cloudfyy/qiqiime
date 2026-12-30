// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/ui/ctrlutil.h"
#include "tools/wubiannotator/model.h"

#include <bitset>
#include <optional>

namespace qiqi::wubi_annotation {

struct WritingStroke {
    size_t index;
    float progress;
};

class Canvas final {
public:
    HRESULT SetGlyph(std::shared_ptr<const Glyph> glyph);
    HRESULT Draw(HDC dc, const RECT& bounds, std::span<const COLORREF> colors,
        std::optional<WritingStroke> writing, const std::bitset<kMaxStrokes>& selected_strokes = {},
        std::optional<size_t> recent_stroke = std::nullopt);
    HRESULT HitTest(const RECT& bounds, POINT point, unsigned& stroke) const noexcept;

private:
    static D2D1_MATRIX_3X2_F Transform(const RECT& bounds) noexcept;
    HRESULT EnsureResources();
    void DrawWriting(WritingStroke stroke) noexcept;
    void ResetResources() noexcept;

    std::shared_ptr<const Glyph> glyph_;
    ScopedD2DFactory factory_;
    ScopedDWriteFactory text_factory_;
    ScopedD2DDcTarget target_;
    ScopedD2DBrush brush_;
    ScopedD2DStrokeStyle rounded_;
    Microsoft::WRL::ComPtr<ID2D1Layer> layer_;
    std::vector<Microsoft::WRL::ComPtr<ID2D1PathGeometry>> paths_;
};

} // namespace qiqi::wubi_annotation
