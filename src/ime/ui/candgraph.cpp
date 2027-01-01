// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/candobj.h"
#include "common/log/logger.h"
#include "common/support/i18n.h"
#include "common/platform/wubisplit.h"
#include "common/support/utf16.h"

#include <algorithm>
#include <format>
#include <new>

namespace qiqi {
namespace {

using namespace wubi_annotation;

constexpr bool TargetsStroke(GlyphKey step, size_t stroke, uint8_t owner) noexcept {
    return (step.target == KeyTarget::Root && step.index == owner) ||
        (step.target == KeyTarget::Stroke && step.index == stroke);
}

} // namespace

void CandidateUI::LoadWubiGlyphPack() noexcept {
    wubi_glyph_pack_.reset();
    UpdateWubiGlyph({});
    if (!show_wubi_graphic_ || !wubi_decomposition_index_) return;
    std::filesystem::path path;
    if (glyph_pack_test_path_.empty()) {
        const HRESULT resolved = ResolveSharedRuntimeDataPath(kGlyphPackName, path);
        if (!log::CheckHResult(resolved, "WubiGraphic::ResolvePack", log::Level::warn, {.keyword = log::Keyword::UI})) return;
    }
    GlyphPack pack;
    const HRESULT opened = pack.Open(glyph_pack_test_path_.empty() ? path : glyph_pack_test_path_,
        wubi_decomposition_index_->Fingerprint());
    if (log::CheckHResult(opened, "WubiGraphic::OpenPack", log::Level::warn, {.keyword = log::Keyword::UI})) {
        wubi_glyph_pack_.emplace(std::move(pack));
        QIQI_LOG_CAT_INFO(log::Keyword::UI, "WubiGraphic::OpenPack loaded offline previews");
    }
}

void CandidateUI::UpdateWubiGlyph(std::wstring_view character) noexcept {
    const auto scalar = wubi_glyph_pack_ ? utf16::SingleUtf16Scalar(character) : 0;
    if (scalar == wubi_glyph_scalar_) return;
    wubi_glyph_scalar_ = scalar;
    wubi_shapes_.clear();
    wubi_glyph_ = {};
    wubi_graphic_code_.clear();
    if (!scalar || !d2d_factory_ || !wubi_glyph_pack_) return;
    GlyphPreview glyph;
    const HRESULT read = wubi_glyph_pack_->Lookup(scalar, glyph);
    if (!log::CheckHResult(read, "WubiGraphic::ReadGlyph", log::Level::warn, {.keyword = log::Keyword::UI}) ||
        read != S_OK) return;
    try {
        std::vector<ComPtr<ID2D1PathGeometry>> shapes;
        shapes.reserve(glyph.paths.size());
        for (const auto& stroke : glyph.paths) {
            const HRESULT created = CreateStrokeGeometry(*d2d_factory_.Get(), stroke, shapes.emplace_back());
            if (!log::CheckHResult(created, "WubiGraphic::CreateGeometry",
                    log::Level::warn, {.keyword = log::Keyword::UI})) return;
        }
        wubi_glyph_ = std::move(glyph);
        wubi_shapes_ = std::move(shapes);
    } catch (const std::bad_alloc&) {
        std::ignore = log::CheckHResult(E_OUTOFMEMORY, "WubiGraphic::AllocateGeometry",
            log::Level::warn, {.keyword = log::Keyword::UI});
    }
}

COLORREF CandidateUI::WubiRootInk(uint8_t root) const noexcept {
    if (root == kUnassignedStroke) return skin_colors_.Get(SkinColor::SecondaryText);
    const auto ink = skin_colors_.Get(SkinColor::CandidateText);
    if (appearance_.high_contrast) return ink;
    const auto background = skin_colors_.Get(SkinColor::Background);
    const auto color = RootColor(root);
    for (int weight = 0; weight < 4; ++weight) {
        const auto channel = [weight](int group, int text) noexcept { return (group * (4 - weight) + text * weight) / 4; };
        const auto mixed = RGB(channel(GetRValue(color), GetRValue(ink)),
            channel(GetGValue(color), GetGValue(ink)), channel(GetBValue(color), GetBValue(ink)));
        if (ColorContrastRatio(mixed, background) >= 4.5) return mixed;
    }
    return ink;
}

std::wstring CandidateUI::FormatWubiIdentifierLabel(wchar_t key) const {
    return ResolveUiLanguage(ui_language_) == UiLanguage::ZhCn
        ? std::format(L"末笔识别码：{}", key)
        : std::format(L"Last-stroke identifier: {}", key);
}

void CandidateUI::AppendWubiGlyphItems(std::vector<PaintItem>& items) const {
    const RECT panel = ViewportRect(wubi_hint_rect_);
    const RECT glyph = ViewportRect(wubi_glyph_rect_);
    const int padding = PaintMetrics().horizontal_padding;
    const LONG left = glyph.right + padding;
    const LONG right = panel.right - padding;
    const LONG key_left = right - line_height_ - padding;
    LONG y = panel.top + PaintMetrics().vertical_padding;
    const auto matched = MatchedGlyphKeys(wubi_glyph_.keys, raw_code_, pinyin_lookup_);
    const auto row = [&](std::wstring title, wchar_t key, uint8_t root, bool pressed) {
        items.push_back({.rect = {left, y, key_left, y + line_height_}, .text = std::move(title),
            .text_color_override = WubiRootInk(root)});
        items.push_back({.rect = {key_left, y, right, y + line_height_}, .text = std::wstring(1, key),
            .selected = pressed, .centered = true, .boxed = !pressed});
        y += line_height_;
    };
    if (wubi_glyph_.keys.empty()) {
        size_t rows = 0;
        for (size_t i = 0; i < wubi_glyph_.roots.size() && rows < 4; ++i) {
            const auto& root = gsl::at(wubi_glyph_.roots, i);
            if (!root.taken) continue;
            row(std::format(L"{}. {}", i + 1, root.name), root.key, gsl::narrow_cast<uint8_t>(i), false);
            ++rows;
        }
    } else {
        for (size_t i = 0; i < wubi_glyph_.keys.size(); ++i) {
            const auto step = gsl::at(wubi_glyph_.keys, i);
            switch (step.target) {
            case KeyTarget::Root:
                row(std::format(L"{}. {}", step.index + 1, gsl::at(wubi_glyph_.roots, step.index).name),
                    step.key, step.index, i < matched);
                break;
            case KeyTarget::Stroke:
                row(ResolveUiLanguage(ui_language_) == UiLanguage::ZhCn
                        ? std::format(L"第 {} 笔", step.index + 1)
                        : std::format(L"Stroke {}", step.index + 1),
                    step.key, gsl::at(wubi_glyph_.owners, step.index), i < matched);
                break;
            case KeyTarget::Identifier:
                row(FormatWubiIdentifierLabel(step.key), step.key, kUnassignedStroke, i < matched);
                break;
            }
        }
    }
    items.push_back({.rect = {left, y, right, y + line_height_}, .text = wubi_graphic_code_,
        .color_role = SkinColor::SecondaryText});
}

void CandidateUI::PaintWubiGlyph(ID2D1SolidColorBrush& brush) const noexcept {
    const RECT bounds = ViewportRect(wubi_glyph_rect_);
    if (::IsRectEmpty(&bounds) || wubi_shapes_.empty()) return;
    const auto matched = MatchedGlyphKeys(wubi_glyph_.keys, raw_code_, pinyin_lookup_);
    const auto steps = std::span(wubi_glyph_.keys).first(matched);
    brush.SetColor(ColorRefToD2DColor(skin_colors_.Get(SkinColor::Border)));
    const auto clip = D2D1::RectF(gsl::narrow_cast<float>(bounds.left), gsl::narrow_cast<float>(bounds.top),
        gsl::narrow_cast<float>(bounds.right), gsl::narrow_cast<float>(bounds.bottom));
    d2d_dc_target_->DrawRectangle(clip, &brush, 1.0f);
    d2d_dc_target_->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
    const auto restore = gsl::finally([this]() noexcept {
        d2d_dc_target_->SetTransform(D2D1::Matrix3x2F::Identity());
        d2d_dc_target_->PopAxisAlignedClip();
    });
    auto transform = GlyphTransform(clip.right - clip.left, clip.bottom - clip.top, 3.0f);
    transform._31 += clip.left;
    transform._32 += clip.top;
    d2d_dc_target_->SetTransform(transform);
    for (size_t i = 0; i < wubi_shapes_.size(); ++i) {
        const auto owner = gsl::at(wubi_glyph_.owners, i);
        const bool active = std::ranges::any_of(steps, [i, owner](GlyphKey step) noexcept {
            return TargetsStroke(step, i, owner);
        });
        brush.SetColor(ColorRefToD2DColor(WubiRootInk(owner)));
        auto* const shape = gsl::at(wubi_shapes_, i).Get();
        d2d_dc_target_->FillGeometry(shape, &brush);
        if (active) {
            DrawStrokeOutline(*d2d_dc_target_.Get(), *shape, brush,
                ColorRefToD2DColor(skin_colors_.Get(SkinColor::Background)),
                ColorRefToD2DColor(skin_colors_.Get(SkinColor::CandidateText)),
                transform._11, TargetsStroke(steps.back(), i, owner) ? 1.5f : 1.0f);
        }
    }
}

} // namespace qiqi
