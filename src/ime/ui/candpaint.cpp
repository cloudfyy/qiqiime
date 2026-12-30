// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/candobj.h"
#include "common/log/logger.h"
#include "ime/fsm/fsm.h"
#include <gsl/gsl>
#include <oleacc.h>
#include <algorithm>
#include <array>

namespace qiqi {
namespace {

bool FillScrollPart(HDC dc, const RECT& rect, COLORREF color) noexcept {
    if (::IsRectEmpty(&rect)) return true;
    if (::SetDCBrushColor(dc, color) == CLR_INVALID ||
        !::FillRect(dc, &rect, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)))) {
        QIQI_LOG_WARN("CandidateUI::PaintSkinnedScrollBar fill failed");
        return false;
    }
    return true;
}

bool PaintScrollArrow(HDC dc, const RECT& rect, bool down, bool pressed, COLORREF color) noexcept {
    const LONG size = std::min(rect.right - rect.left, rect.bottom - rect.top);
    if (size < 4) return true;
    const LONG radius = std::max(1L, size / 4);
    const LONG x = rect.left + (rect.right - rect.left) / 2;
    const LONG y = rect.top + (rect.bottom - rect.top) / 2 + (pressed ? 1 : 0);
    const LONG direction = down ? 1 : -1;
    const std::array points{POINT{x - radius, y - direction * radius},
        POINT{x + radius, y - direction * radius}, POINT{x, y + direction * radius}};
    if (::SetDCBrushColor(dc, color) == CLR_INVALID ||
        !::Polygon(dc, points.data(), gsl::narrow_cast<int>(points.size()))) {
        QIQI_LOG_WARN("CandidateUI::PaintSkinnedScrollBar arrow failed");
        return false;
    }
    return true;
}

} // namespace

bool CandidateUI::PaintSkinnedScrollBar(HWND window, HDC dc) const noexcept {
    if (!dc || !UsesEmojiSkin() ||
        (::GetWindowLongPtrW(window, GWL_STYLE) & WS_VSCROLL) == 0) return false;

    SCROLLBARINFO info{.cbSize = sizeof(info)};
    if (!::GetScrollBarInfo(window, OBJID_VSCROLL, &info)) {
        QIQI_LOG_WARN("CandidateUI::GetScrollBarInfo failed (error={})", ::GetLastError());
        return false;
    }
    if ((gsl::at(info.rgstate, 0) & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) ||
        ::IsRectEmpty(&info.rcScrollBar)) return false;
    RECT window_rect{};
    if (!::GetWindowRect(window, &window_rect)) {
        QIQI_LOG_WARN("CandidateUI::GetWindowRect(scrollbar) failed (error={})", ::GetLastError());
        return false;
    }
    RECT track = info.rcScrollBar;
    ::OffsetRect(&track, -window_rect.left, -window_rect.top);
    const ScopedSaveDC saved(dc);
    const ScopedSelectObject brush(dc, ::GetStockObject(DC_BRUSH));
    const ScopedSelectObject pen(dc, ::GetStockObject(NULL_PEN));
    if (!saved || !brush || !pen) {
        QIQI_LOG_WARN("CandidateUI::PaintSkinnedScrollBar could not select GDI objects");
        return false;
    }
    const auto color = [this](SkinColor role) noexcept { return skin_colors_.Get(role); };
    if (!FillScrollPart(dc, track, color(SkinColor::Background))) return false;

    const LONG arrow_height = std::clamp<LONG>(info.dxyLineButton, 0, (track.bottom - track.top) / 2);
    const RECT up{track.left, track.top, track.right, track.top + arrow_height};
    const RECT down{track.left, track.bottom - arrow_height, track.right, track.bottom};
    const auto paint_arrow = [&](const RECT& rect, DWORD state, bool points_down) noexcept {
        const bool pressed = (state & STATE_SYSTEM_PRESSED) != 0;
        if (pressed && !FillScrollPart(dc, rect, color(SkinColor::SelectedBackground))) return false;
        return PaintScrollArrow(dc, rect, points_down, pressed,
            color(pressed ? SkinColor::SelectedText : (state & STATE_SYSTEM_UNAVAILABLE)
                ? SkinColor::PageDisabledText : SkinColor::PageEnabledText));
    };
    if (!paint_arrow(up, gsl::at(info.rgstate, 1), false) ||
        !paint_arrow(down, gsl::at(info.rgstate, 5), true)) return false;
    const LONG inset = std::min<LONG>(ScaleByDpi(2), (track.right - track.left - 1) / 2);
    const LONG thumb_top = std::clamp<LONG>(track.top + info.xyThumbTop, up.bottom, down.top);
    const LONG thumb_bottom = std::clamp<LONG>(track.top + info.xyThumbBottom, thumb_top, down.top);
    const RECT thumb{track.left + inset, thumb_top, track.right - inset, thumb_bottom};
    return FillScrollPart(dc, thumb, color(SkinColor::SelectedBorder)) &&
        FillScrollPart(dc, {track.left, track.top, track.left + 1, track.bottom}, color(SkinColor::Border));
}

void CandidateUI::InitDirect2DAndDirectWrite() noexcept {
    if (!CreateD2DDcTargetAndDWrite(d2d_factory_, dwrite_factory_, d2d_dc_target_)) {
        QIQI_LOG_WARN("CandidateUI::InitDirect2DAndDirectWrite incomplete (d2d={}, dwrite={}, target={}); GDI fallback active",
                      d2d_factory_.IsValid(), dwrite_factory_.IsValid(), d2d_dc_target_.IsValid());
    }
}

CandidatePaintMetrics CandidateUI::PaintMetrics() const noexcept {
    return {font_.Get(), line_height_, ScaleByDpi(preferences_.easy_reading ? 8 : 2),
        ScaleByDpi(preferences_.easy_reading ? 8 : 1), ScaleByDpi(2)};
}

std::vector<CandidateUI::PaintItem> CandidateUI::BuildPaintItems(bool wubi_graphic) const {
    std::vector<PaintItem> items;
    std::vector<PaintItem> fixed_items;
    if (emoji_search_) {
        fixed_items.push_back({
            RECT{0, 0, content_width_, emoji_chrome_bottom_},
            L"",
            false,
            true,
            true,
            false,
            SkinColor::CandidateText,
            PaintItem::SelectionStyle::Filled,
            false,
            true,
        });
        fixed_items.push_back({
            emoji_title_rect_,
            std::wstring(EmojiSearchTitle()),
            false,
            true,
            true,
            false,
            SkinColor::CodeText,
        });
        fixed_items.push_back({
            emoji_close_rect_,
            L"\u00D7",
            false,
            false,
            true,
            true,
            SkinColor::CandidateText,
        });
    }
    const RECT search_rect = emoji_search_ ? header_rect_ : ViewportRect(header_rect_);
    fixed_items.push_back({
        search_rect,
        header_label_,
        false,
        !emoji_search_,
        true,
        false,
        emoji_search_ && raw_code_.empty() ? SkinColor::SecondaryText : SkinColor::CodeText,
        PaintItem::SelectionStyle::Filled,
        emoji_search_,
    });
    if (emoji_search_ && raw_code_.empty() && !UsesEmojiSkin() && !appearance_.high_contrast) {
        const COLORREF gray = appearance_.palette.is_dark ? RGB(176, 176, 176) : RGB(105, 105, 105);
        if (ColorContrastRatio(gray, skin_colors_.Get(SkinColor::Background)) >= 4.5) {
            fixed_items.back().text_color_override = gray;
        }
    }
    if (emoji_search_) {
        for (size_t index = 0; index < emoji_tab_rects_.size(); ++index) {
            fixed_items.push_back({gsl::at(emoji_tab_rects_, index), std::wstring(EmojiTabIcon(index)),
                index == ActiveEmojiTab(), true, true, true, SkinColor::CandidateText,
                PaintItem::SelectionStyle::Underline});
        }
    }
    if (wubi_graphic) {
        AppendWubiGlyphItems(items);
    } else if (!wubi_hint_label_.empty()) {
        items.push_back({ViewportRect(wubi_hint_rect_), wubi_hint_label_,
            false, false, true, false, SkinColor::SecondaryText});
    }
    for (size_t i = 0; i < candidate_labels_.size(); ++i) {
        const RECT rect = ViewportRect(gsl::at(candidate_hit_rects_, i));
        if (emoji_search_) {
            if (rect.top >= popup_height_) break;
            if (rect.bottom <= emoji_chrome_bottom_) continue;
        }
        items.push_back({rect, gsl::at(candidate_labels_, i),
                         i == selected_in_page_, false, true, emoji_search_,
                         SkinColor::CandidateText,
                         emoji_search_ ? PaintItem::SelectionStyle::Outline :
                             PaintItem::SelectionStyle::Filled});
    }
    if (candidate_labels_.empty()) {
        items.push_back({ViewportRect(empty_rect_), empty_label_, false, false, true, false, SkinColor::EmptyText});
    }
    if (const size_t page_count = ComputeTotalPages(all_candidates_.size(), page_size_); page_count > 1) {
        items.push_back({PrevPageButtonRect(), prev_page_label_,
                         false, true, current_page_ > 0, true, SkinColor::PageEnabledText});
        items.push_back({NextPageButtonRect(), next_page_label_,
                         false, true, current_page_ + 1 < page_count, true,
                         SkinColor::PageEnabledText});
    }
    if (emoji_search_) {
        items.append_range(fixed_items);
    } else {
        items.insert(items.begin(), fixed_items.front());
    }
    return items;
}

bool CandidateUI::PaintPopupDirect2D(HDC hdc, const RECT& client_rect, std::span<const PaintItem> items,
    const CandidatePaintMetrics& metrics) const noexcept {
    if (!hdc || !d2d_dc_target_ || !dwrite_text_format_) return false;
    const ScopedSelectObject select_font(hdc, metrics.font);
    const auto colors = ResolveCandidatePaintFrameColors(skin_colors_);
    const auto brush = CreateSolidBrush(d2d_dc_target_.Get(),
        ColorRefToD2DColor(skin_colors_.Get(SkinColor::CandidateText)));
    if (!brush) return false;
    const auto as_d2d = [](const RECT& rect) noexcept {
        return D2D1::RectF(static_cast<float>(rect.left), static_cast<float>(rect.top),
                           static_cast<float>(rect.right), static_cast<float>(rect.bottom));
    };
    HRESULT end_hr = S_OK;
    {
        const ScopedD2DDcDraw draw_guard(d2d_dc_target_.Get(), hdc, client_rect, &end_hr);
        if (!draw_guard) return false;
        d2d_dc_target_->Clear(ColorRefToD2DColor(colors.background));
        PaintWubiGlyph(*brush.Get());
        for (const PaintItem& item : items) {
            if (!IsCandidatePaintRowVisible(item, client_rect)) continue;
            if (item.opaque_background) {
                brush->SetColor(ColorRefToD2DColor(colors.background));
                d2d_dc_target_->FillRectangle(as_d2d(item.rect), brush.Get());
            }
            if (item.selected) {
                if (item.selection_style == PaintItem::SelectionStyle::Filled) {
                    brush->SetColor(ColorRefToD2DColor(colors.selection_background));
                    d2d_dc_target_->FillRectangle(as_d2d(item.rect), brush.Get());
                }
                brush->SetColor(ColorRefToD2DColor(colors.selection_border));
                if (item.selection_style == PaintItem::SelectionStyle::Underline) {
                    const auto underline = D2D1::RectF(
                        static_cast<float>(item.rect.left),
                        static_cast<float>(item.rect.bottom - metrics.selection_border_width),
                        static_cast<float>(item.rect.right),
                        static_cast<float>(item.rect.bottom));
                    d2d_dc_target_->FillRectangle(underline, brush.Get());
                } else {
                    d2d_dc_target_->DrawRectangle(as_d2d(item.rect), brush.Get(),
                        static_cast<float>(metrics.selection_border_width));
                }
            }
            if (item.boxed) {
                brush->SetColor(ColorRefToD2DColor(colors.border));
                d2d_dc_target_->DrawRectangle(as_d2d(item.rect), brush.Get(),
                    static_cast<float>(metrics.selection_border_width));
            }
            const COLORREF color = CandidatePaintTextColor(skin_colors_, item);
            brush->SetColor(ColorRefToD2DColor(color));
            ForEachCandidatePaintLine(item, metrics, [&](std::wstring_view line, RECT line_rect) noexcept {
                if (item.centered) {
                    line_rect.left += std::max(0, (gsl::narrow_cast<int>(line_rect.right - line_rect.left) -
                        MeasureTextWidth(hdc, line)) / 2);
                }
                const auto options = emoji_search_ ?
                    D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT :
                    D2D1_DRAW_TEXT_OPTIONS_CLIP;
                d2d_dc_target_->DrawTextW(line.data(), gsl::narrow_cast<UINT32>(line.size()),
                    dwrite_text_format_.Get(), as_d2d(line_rect), brush.Get(), options);
            });
        }
        brush->SetColor(ColorRefToD2DColor(colors.border));
        d2d_dc_target_->DrawRectangle(D2D1::RectF(0.5f, 0.5f, static_cast<float>(client_rect.right) - 0.5f,
            static_cast<float>(client_rect.bottom) - 0.5f), brush.Get());
    }
    if (FAILED(end_hr)) {
        QIQI_LOG_WARN("CandidateUI::PaintPopupDirect2D EndDraw failed (hr=0x{:08x}); falling back to GDI rendering",
                      gsl::narrow_cast<unsigned int>(end_hr));
        d2d_dc_target_.Reset();
        return false;
    }
    return true;
}

void CandidateUI::PaintPopup(HDC hdc, const RECT& client_rect) const {
    const int width = client_rect.right - client_rect.left;
    const int height = client_rect.bottom - client_rect.top;
    if (width <= 0 || height <= 0) return;
    const ScopedMemoryDC buffer(::CreateCompatibleDC(hdc));
    if (!buffer) {
        QIQI_LOG_WARN("CandidateUI::CreateCompatibleDC failed (error={}); painting without buffer", ::GetLastError());
        PaintPopupContent(hdc, client_rect);
        return;
    }
    const ScopedGdiHandle<HBITMAP> bitmap(::CreateCompatibleBitmap(hdc, width, height));
    if (!bitmap) {
        QIQI_LOG_WARN("CandidateUI::CreateCompatibleBitmap failed (error={}); painting without buffer", ::GetLastError());
        PaintPopupContent(hdc, client_rect);
        return;
    }
    const ScopedSelectObject select_bitmap(buffer.Get(), bitmap.Get());
    if (!select_bitmap) {
        QIQI_LOG_WARN("CandidateUI::SelectObject(buffer) failed; painting without buffer");
        PaintPopupContent(hdc, client_rect);
        return;
    }
    // Both renderers finish the complete frame before touching the visible DC.
    PaintPopupContent(buffer.Get(), client_rect);
    if (!::BitBlt(hdc, client_rect.left, client_rect.top, width, height,
                  buffer.Get(), client_rect.left, client_rect.top, SRCCOPY)) {
        QIQI_LOG_WARN("CandidateUI::BitBlt failed (error={}); painting without buffer", ::GetLastError());
        PaintPopupContent(hdc, client_rect);
    }
}

void CandidateUI::PaintPopupContent(HDC hdc, const RECT& client_rect) const {
    const bool graphic = !::IsRectEmpty(&wubi_glyph_rect_);
    const auto items = BuildPaintItems(graphic);
    const auto metrics = PaintMetrics();
    if (PaintPopupDirect2D(hdc, client_rect, items, metrics)) return;
    if (graphic) {
        std::ignore = PaintCandidateItemsGdi(hdc, client_rect, BuildPaintItems(), metrics, skin_colors_);
    } else {
        std::ignore = PaintCandidateItemsGdi(hdc, client_rect, items, metrics, skin_colors_);
    }
}


} // namespace qiqi
