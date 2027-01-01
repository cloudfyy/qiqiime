// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/candobj.h"
#include "ime/ui/candlayout.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"
#include "ime/fsm/fsm.h"
#include <gsl/gsl>
#include <algorithm>
#include <cmath>

namespace qiqi {
namespace {
constexpr float kTextMeasurementWidth = 4096.0f;
constexpr int kFallbackCharacterWidth = 12;
constexpr int kHorizontalMargin = 10;
constexpr int kCandidateGap = 16;
constexpr int kHeaderTop = 6;
constexpr int kCandidateRowTop = 32;
constexpr int kBottomPadding = 4;
constexpr int kEmojiPopupMaxHeight = 480;
constexpr int kEmojiPopupMinWidth = 440;
constexpr int kPageButtonWidth = 20;
constexpr int kPageButtonGap = 4;
constexpr int kCaretGapPx = 4;
} // namespace

void CandidateUI::UpdateDpiAndFont(UINT new_dpi) noexcept {
    const UINT effective_dpi = new_dpi > 0 ? new_dpi : 96u;
    const int text_scale_percent = TextScalePercent(preferences_.text_scale);
    if (font_.IsValid() && dpi_ == effective_dpi && font_scale_percent_ == text_scale_percent) {
        return;
    }
    dpi_ = effective_dpi;
    font_scale_percent_ = text_scale_percent;
    popup_height_ = ScaleByDpi(kPopupHeight);

    font_ = CreateCandidateFont(
        font_preferences_, kCandidateFontDefaultHeightPx, dpi_, preferences_.text_scale);
    if (!font_) {
        QIQI_LOG_ERROR("CandidateUI custom font unavailable; using the system UI font");
        font_ = CreateUiFont(ScaleText(kCandidateFontDefaultHeightPx), FW_NORMAL);
    }
    const ScopedWindowDC dc(hwnd_.Get());
    const ScopedSelectObject select_font(dc.Get(), font_.Get());
    TEXTMETRICW metrics{};
    line_height_ = dc && ::GetTextMetricsW(dc.Get(), &metrics)
        ? std::max(ScaleText(24), gsl::narrow_cast<int>(metrics.tmHeight + metrics.tmExternalLeading))
        : ScaleText(24);

    if (dwrite_factory_) {
        LOGFONTW font_details{};
        std::ignore = ::GetObjectW(font_.Get(), sizeof(font_details), &font_details);
        if (log::CheckHResult(dwrite_factory_->CreateTextFormat(
                gsl::at(font_details.lfFaceName, 0) ? std::data(font_details.lfFaceName) : L"Microsoft YaHei UI",
                nullptr,
                static_cast<DWRITE_FONT_WEIGHT>(font_details.lfWeight),
                font_details.lfItalic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                static_cast<float>(std::abs(gsl::narrow_cast<int>(font_details.lfHeight))),
                L"zh-CN",
                dwrite_text_format_.Put()), "CandidateUI::CreateTextFormat") &&
            dwrite_text_format_) {
            std::ignore = log::CheckHResult(dwrite_text_format_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP),
                                           "CandidateUI::SetWordWrapping");
            std::ignore = log::CheckHResult(dwrite_text_format_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR),
                                           "CandidateUI::SetParagraphAlignment");
        }
    }
}

int CandidateUI::MeasureTextWidth(HDC fallback_dc, std::wstring_view text) const noexcept {
    if (text.empty()) {
        return 0;
    }
    int width = 0;
    if (dwrite_factory_ && dwrite_text_format_) {
        ScopedDWriteTextLayout layout;
        if (log::CheckHResult(dwrite_factory_->CreateTextLayout(
                text.data(),
                gsl::narrow_cast<UINT32>(text.size()),
                dwrite_text_format_.Get(),
                kTextMeasurementWidth,
                static_cast<float>(popup_height_),
                layout.Put()), "CandidateUI::CreateTextLayout", log::Level::debug) &&
            layout) {
            DWRITE_TEXT_METRICS metrics{};
            if (log::CheckHResult(layout->GetMetrics(&metrics), "CandidateUI::GetMetrics", log::Level::debug)) {
                width = gsl::narrow_cast<int>(std::ceil(metrics.widthIncludingTrailingWhitespace));
            }
        }
    }
    if (fallback_dc) {
        SIZE sz{};
        if (::GetTextExtentPoint32W(
                fallback_dc, text.data(), gsl::narrow_cast<int>(text.size()), &sz)) {
            return std::max(width, gsl::narrow_cast<int>(sz.cx));
        }
    }
    return std::max(width, gsl::narrow_cast<int>(text.size()) * ScaleText(kFallbackCharacterWidth));
}

std::wstring CandidateUI::WrapText(HDC dc, std::wstring_view text, int width) const {
    std::wstring wrapped;
    while (!text.empty()) {
        const size_t newline = text.find(L'\n');
        const size_t limit = newline == std::wstring_view::npos ? text.size() : newline;
        size_t low = 0;
        size_t high = limit;
        while (low < high) {
            const size_t middle = low + (high - low + 1) / 2;
            if (MeasureTextWidth(dc, text.substr(0, middle)) <= width) low = middle;
            else high = middle - 1;
        }
        size_t count = std::max<size_t>(1, low);
        count = std::min(count, text.size());
        if (count < text.size() && IS_HIGH_SURROGATE(gsl::at(text, count - 1)) && IS_LOW_SURROGATE(gsl::at(text, count))) {
            count = count > 1 ? count - 1 : std::min<size_t>(2, text.size());
        }
        if (limit == 0) count = 0;
        wrapped.append(text.substr(0, count));
        text.remove_prefix(count);
        if (!text.empty()) {
            wrapped += L'\n';
            if (text.front() == L'\n') text.remove_prefix(1);
        }
    }
    return wrapped;
}

std::wstring CandidateUI::FormatHeaderText() const {
    const auto& str = GetUiStrings(ui_language_);
    const size_t total_pages = ComputeTotalPages(all_candidates_.size(), page_size_);
    std::wstring header;
    if (emoji_search_) {
        header.assign(L"\U0001F50D ");
        header += raw_code_.empty()
            ? LocalizedUiText(
                ui_language_,
                L"\u8F93\u5165\u82F1\u6587\u6216\u62FC\u97F3\u641C\u7D22\u8868\u60C5\u548C\u7B26\u53F7",
                L"Type English or pinyin to search emoji and symbols")
            : raw_code_;
    } else {
        header = std::wstring(str.candidate_header_prefix) + raw_code_ + L"]";
    }
    if (total_pages > 1) {
        header += L"  (" + std::to_wstring(current_page_ + 1) + L"/" + std::to_wstring(total_pages) + L")";
    }
    return header;
}

std::wstring_view CandidateUI::EmojiSearchTitle() const noexcept {
    return LocalizedUiText(
        ui_language_,
        L"\u641C\u7D22\u8868\u60C5\u548C\u7B26\u53F7",
        L"Search emoji and symbols");
}

std::wstring_view CandidateUI::EmojiTabIcon(size_t index) noexcept {
    static constexpr std::array<std::wstring_view, kEmojiTabs> icons{
        L"\u2606", L"\U0001F600", L"\U0001F44B", L"\U0001F436", L"\U0001F34E",
        L"\U0001F697", L"\u26BD", L"\U0001F4A1", L"\U0001F523",
        L"\U0001F6A9", L"\u03A9",
    };
    return gsl::at(icons, index);
}

std::wstring_view CandidateUI::EmojiTabName(size_t index) const noexcept {
    constexpr std::array<std::pair<std::wstring_view, std::wstring_view>, kEmojiTabs> names{{
        {L"\u5168\u90E8", L"All emoji and symbols"},
        {L"\u7B11\u8138\u4E0E\u60C5\u7EEA", L"Smileys & emotion"},
        {L"\u4EBA\u7269\u4E0E\u8EAB\u4F53", L"People & body"},
        {L"\u52A8\u7269\u4E0E\u81EA\u7136", L"Animals & nature"},
        {L"\u98DF\u7269\u4E0E\u996E\u54C1", L"Food & drink"},
        {L"\u65C5\u884C\u4E0E\u5730\u70B9", L"Travel & places"},
        {L"\u6D3B\u52A8", L"Activities"},
        {L"\u7269\u54C1", L"Objects"},
        {L"\u7B26\u53F7", L"Symbols"},
        {L"\u65D7\u5E1C", L"Flags"},
        {L"\u8F93\u5165\u7B26\u53F7", L"Input symbols"},
    }};
    return ResolveUiLanguage(ui_language_) == UiLanguage::ZhCn
        ? gsl::at(names, index).first
        : gsl::at(names, index).second;
}

size_t CandidateUI::ActiveEmojiTab() const noexcept {
    return emoji_group_ ? gsl::narrow_cast<size_t>(std::to_underlying(*emoji_group_) + 1) : 0;
}

std::wstring CandidateUI::FormatCandidateLabel(size_t index_in_page, std::wstring_view candidate_text) const {
    const std::wstring prefix = std::to_wstring(index_in_page + 1) + L"." + std::wstring(candidate_text);
    return (index_in_page == selected_in_page_) ? (L"[" + prefix + L"]") : prefix;
}

void CandidateUI::RecalculatePopupLayout() {
    candidate_hit_rects_.clear();
    candidate_labels_.clear();
    wubi_hint_label_.clear();
    wubi_hint_rect_ = {};
    wubi_glyph_rect_ = {};
    emoji_title_rect_ = {};
    emoji_close_rect_ = {};
    prev_page_hit_rect_ = {};
    next_page_hit_rect_ = {};
    const ScopedWindowDC screen_dc(hwnd_.Get());
    const ScopedSelectObject sel_font(screen_dc.Get(), font_.Get());

    const int margin_x = std::min(ScaleByDpi(kHorizontalMargin), std::max(0, available_width_ / 8));
    const int item_gap = ScaleByDpi(kCandidateGap);
    const auto metrics = PaintMetrics();
    const int padding = metrics.horizontal_padding;
    const int vertical_padding = metrics.vertical_padding;
    const auto line_count = [](std::wstring_view label) noexcept {
        return gsl::narrow_cast<int>(std::ranges::count(label, L'\n')) + 1;
    };
    const int row_height = std::max(line_height_ + vertical_padding * 2, ScaleByDpi(preferences_.easy_reading ? 44 : 28));
    const bool vertical = layout_ == CandidateLayout::Vertical;
    const size_t total_pages = ComputeTotalPages(all_candidates_.size(), page_size_);
    const auto page_labels = ResolveCandidatePageLabels(ui_language_, preferences_);
    const int button_width = preferences_.easy_reading
        ? std::max(
              ScaleByDpi(44),
              std::max(MeasureTextWidth(screen_dc.Get(), page_labels.previous),
                       MeasureTextWidth(screen_dc.Get(), page_labels.next)) + padding * 2)
        : ScaleByDpi(kPageButtonWidth);
    const int button_gap = ScaleByDpi(kPageButtonGap);
    const int navigation_width = total_pages > 1 ? button_width * 2 + button_gap : 0;
    const auto header_text = FormatHeaderText();
    const int search_padding = emoji_search_ ? padding * 2 : 0;
    const int header_width = MeasureTextWidth(screen_dc.Get(), header_text) + search_padding;
    int natural_width = (emoji_search_ && vertical ? 0 : header_width) +
        navigation_width + margin_x * 2 + (navigation_width ? item_gap : 0);
    int candidate_width = vertical ? 0 : margin_x;
    const auto [start, end] = ComputePageRange(all_candidates_.size(), page_size_, current_page_);
    for (size_t i = start; !emoji_search_ && i < end; ++i) {
        const int width = std::max(MeasureTextWidth(screen_dc.Get(), FormatCandidateLabel(i - start, gsl::at(all_candidates_, i))) + padding * 2,
                                   ScaleByDpi(preferences_.easy_reading ? 44 : 0));
        candidate_width = vertical ? std::max(candidate_width, width) : candidate_width + width + item_gap;
    }
    if (start >= end) candidate_width = MeasureTextWidth(screen_dc.Get(), GetUiStrings(ui_language_).candidate_empty);
    natural_width = std::max(natural_width, candidate_width + margin_x * 2);
    if (emoji_search_) {
        const int minimum_width = ScaleByDpi(
            vertical ? CandidateUI::kPopupWidth : kEmojiPopupMinWidth);
        natural_width = std::max(minimum_width, natural_width +
            ::GetSystemMetricsForDpi(SM_CXVSCROLL, dpi_));
    } else if (!vertical || !wubi_decomposition_hint_.empty()) {
        natural_width = std::max(ScaleByDpi(kPopupWidth), natural_width);
    }
    popup_width_ = std::clamp(natural_width, 1, available_width_);
    const int glyph_size = ScaleByDpi(72);
    int min_wubi_footer_width = ScaleText(245);
    if (const auto identifier = std::ranges::find(wubi_glyph_.keys, wubi_annotation::KeyTarget::Identifier,
            &wubi_annotation::GlyphKey::target);
        identifier != wubi_glyph_.keys.end()) {
        // Reserve the glyph, keycap, panel gutters and both label text insets.
        const int reserved_width = glyph_size + line_height_ + padding * 6;
        min_wubi_footer_width = std::max(min_wubi_footer_width,
            reserved_width + MeasureTextWidth(screen_dc.Get(), FormatWubiIdentifierLabel(identifier->key)));
    }

    // A second pass reserves the native scrollbar before wrapping, not after sizing.
    for (const int pass : {0, 1}) {
        const int scrollbar = pass == 1 ? ::GetSystemMetricsForDpi(SM_CXVSCROLL, dpi_) : 0;
        content_width_ = std::max(1, popup_width_ - scrollbar);
        const int inner_width = std::max(1, content_width_ - margin_x * 2);
        int nav_top = ScaleByDpi(kHeaderTop);
        if (emoji_search_) {
            const int title_right = content_width_ - margin_x;
            const int close_width = ScaleByDpi(28);
            emoji_title_rect_ = {
                margin_x,
                nav_top,
                std::max(margin_x, title_right - close_width),
                nav_top + row_height,
            };
            emoji_close_rect_ = {
                std::max(margin_x, title_right - close_width),
                nav_top,
                title_right,
                nav_top + row_height,
            };
            nav_top = emoji_title_rect_.bottom + vertical_padding;
        }
        const bool nav_same_row = navigation_width > 0 && navigation_width + item_gap < inner_width;
        const int header_available = nav_same_row ? inner_width - navigation_width - item_gap : inner_width;
        header_label_ = WrapText(screen_dc.Get(), header_text, std::max(1, header_available - search_padding));
        const int header_text_height = line_count(header_label_) * line_height_;
        const int header_height = emoji_search_
            ? std::max(row_height, header_text_height + vertical_padding * 2)
            : header_text_height;
        const bool try_wubi_footer = !emoji_search_ && !wubi_decomposition_hint_.empty() && wubi_glyph_pack_ &&
            d2d_dc_target_ && inner_width >= min_wubi_footer_width;
        header_rect_ = {margin_x, nav_top, margin_x + header_available, nav_top + header_height};
        int row_top = std::max(ScaleByDpi(kCandidateRowTop), nav_top + header_height + vertical_padding);
        if (navigation_width) {
            const int top = nav_same_row ? nav_top : row_top;
            const bool stacked = navigation_width > inner_width;
            const int actual_button_width = stacked ? inner_width : button_width;
            const int right = content_width_ - margin_x;
            prev_page_label_ = WrapText(screen_dc.Get(), page_labels.previous,
                std::max(1, actual_button_width - padding * 2));
            next_page_label_ = WrapText(screen_dc.Get(), page_labels.next,
                std::max(1, actual_button_width - padding * 2));
            const int label_lines = std::max(line_count(prev_page_label_), line_count(next_page_label_));
            const int navigation_height = preferences_.easy_reading
                ? std::max(row_height, label_lines * line_height_ + padding * 2) : line_height_;
            const int next_top = stacked ? top + navigation_height + vertical_padding : top;
            next_page_hit_rect_ = {right - actual_button_width, next_top, right, next_top + navigation_height};
            const int previous_right = stacked ? right : right - actual_button_width - button_gap;
            prev_page_hit_rect_ = {previous_right - actual_button_width, top, previous_right, top + navigation_height};
            row_top = std::max(row_top, next_top + navigation_height + vertical_padding);
        }
        if (emoji_search_) {
            const int tabs = gsl::narrow_cast<int>(emoji_tab_rects_.size());
            for (int index = 0; index < tabs; ++index) {
                gsl::at(emoji_tab_rects_, index) = {margin_x + inner_width * index / tabs, row_top,
                    margin_x + inner_width * (index + 1) / tabs, row_top + row_height};
            }
            row_top += row_height + vertical_padding;
            emoji_chrome_bottom_ = row_top;
        } else {
            emoji_chrome_bottom_ = 0;
            if (!wubi_decomposition_hint_.empty()) {
                wubi_hint_label_ = WrapText(screen_dc.Get(), wubi_decomposition_hint_,
                    std::max(1, inner_width - padding * 2));
                if (!try_wubi_footer) {
                    const int height = line_count(wubi_hint_label_) * line_height_ + vertical_padding * 2;
                    wubi_hint_rect_ = {margin_x, row_top, margin_x + inner_width, row_top + height};
                    row_top = wubi_hint_rect_.bottom + vertical_padding;
                }
            }
        }
        const int candidate_top = row_top;
        candidate_hit_rects_.clear();
        candidate_labels_.clear();
        int cursor_x = margin_x;
        int row_bottom = row_top + row_height;
        for (size_t i = start; i < end; ++i) {
            if (emoji_search_) {
                if (vertical) {
                    candidate_hit_rects_.push_back(
                        {margin_x, row_top, margin_x + inner_width, row_top + row_height});
                    row_bottom = row_top + row_height;
                    row_top += row_height;
                } else {
                    constexpr int columns = gsl::narrow_cast<int>(EmojiSession::kColumns);
                    const int offset = gsl::narrow_cast<int>(i - start);
                    const int column = offset % columns;
                    const int top = row_top + (offset / columns) * row_height;
                    candidate_hit_rects_.push_back({margin_x + inner_width * column / columns, top,
                        margin_x + inner_width * (column + 1) / columns, top + row_height});
                    row_bottom = top + row_height;
                }
                candidate_labels_.push_back(gsl::at(integrated_candidates_, i));
                continue;
            }
            const std::wstring label = FormatCandidateLabel(i - start, gsl::at(all_candidates_, i));
            const int width = vertical ? inner_width : std::min(inner_width,
                std::max(MeasureTextWidth(screen_dc.Get(), label) + padding * 2, ScaleByDpi(preferences_.easy_reading ? 44 : 0)));
            if (cursor_x > margin_x && (vertical || cursor_x + width > content_width_ - margin_x)) {
                row_top = row_bottom;
                cursor_x = margin_x;
            }
            std::wstring wrapped = WrapText(screen_dc.Get(), label, std::max(1, width - padding * 2));
            const int height = std::max(row_height, line_count(wrapped) * line_height_ + vertical_padding * 2);
            candidate_hit_rects_.push_back(RECT{cursor_x, row_top, cursor_x + width, row_top + height});
            candidate_labels_.push_back(std::move(wrapped));
            row_bottom = std::max(row_bottom, row_top + height);
            cursor_x += width + item_gap;
        }
        if (start >= end) {
            empty_label_ = WrapText(screen_dc.Get(), GetUiStrings(ui_language_).candidate_empty, inner_width);
            const int empty_height = std::max(row_height,
                line_count(empty_label_) * line_height_ + vertical_padding * 2);
            empty_rect_ = {margin_x, row_top, margin_x + inner_width, row_top + empty_height};
            row_bottom = row_top + empty_height;
        }
        if (try_wubi_footer) {
            const int footer_top = row_bottom + vertical_padding;
            const int footer_height = std::max(glyph_size, line_height_ * 5) + vertical_padding * 2;
            const int text_height = line_count(wubi_hint_label_) * line_height_ + vertical_padding * 2;
            if (footer_top + footer_height + ScaleByDpi(kBottomPadding) <= available_height_ &&
                (!wubi_shapes_.empty() || text_height <= footer_height)) {
                wubi_hint_rect_ = {margin_x, footer_top, margin_x + inner_width, footer_top + footer_height};
                row_bottom = footer_top + footer_height;
                if (!wubi_shapes_.empty()) {
                    const int left = margin_x + padding;
                    const int top = footer_top + (footer_height - glyph_size) / 2;
                    wubi_glyph_rect_ = {left, top, left + glyph_size, top + glyph_size};
                }
            } else {
                wubi_hint_rect_ = {margin_x, candidate_top, margin_x + inner_width, candidate_top + text_height};
                const int shift = text_height + vertical_padding;
                for (auto& rect : candidate_hit_rects_) ::OffsetRect(&rect, 0, shift);
                row_bottom += shift;
            }
        }
        content_height_ = std::max(ScaleByDpi(kPopupHeight), row_bottom + ScaleByDpi(kBottomPadding));
        const int max_popup_height = emoji_search_
            ? std::min(available_height_, ScaleByDpi(kEmojiPopupMaxHeight))
            : available_height_;
        popup_height_ = std::min(content_height_, max_popup_height);
        if (content_height_ <= max_popup_height || pass == 1) break;
    }
    scroll_offset_ = std::clamp(scroll_offset_, 0, std::max(0, content_height_ - popup_height_));
    if (selected_in_page_ < candidate_hit_rects_.size()) {
        RECT selected = gsl::at(candidate_hit_rects_, selected_in_page_);
        const int visible_top = emoji_search_ ? emoji_chrome_bottom_ : 0;
        if (!wubi_hint_label_.empty() && wubi_hint_rect_.top < selected.top &&
            selected.bottom - wubi_hint_rect_.top <= popup_height_ - visible_top) {
            selected.top = wubi_hint_rect_.top;
        }
        if (selected.top - scroll_offset_ < visible_top ||
            selected.bottom - selected.top > popup_height_ - visible_top) {
            scroll_offset_ = selected.top - visible_top;
        } else if (selected.bottom - scroll_offset_ > popup_height_) {
            scroll_offset_ = selected.bottom - popup_height_;
        }
    }
    scroll_offset_ = std::clamp(scroll_offset_, 0, std::max(0, content_height_ - popup_height_));
}


RECT CandidateUI::ViewportRect(RECT rect) const noexcept {
    if (rect.right > rect.left) ::OffsetRect(&rect, 0, -scroll_offset_);
    return rect;
}

void CandidateUI::UpdateScrollBar() const noexcept {
    if (!hwnd_) return;
    if (content_height_ <= popup_height_) {
        return;
    }
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL;
    info.nMin = 0;
    info.nMax = std::max(0, content_height_ - 1);
    info.nPage = gsl::narrow_cast<UINT>(popup_height_);
    info.nPos = scroll_offset_;
    SCROLLINFO current{};
    current.cbSize = sizeof(current);
    current.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    if (::GetScrollInfo(hwnd_.Get(), SB_VERT, &current)) {
        if (current.nMin == info.nMin && current.nMax == info.nMax &&
            current.nPage == info.nPage && current.nPos == info.nPos) return;
    } else {
        QIQI_LOG_WARN("CandidateUI::GetScrollInfo failed (error={})", ::GetLastError());
    }
    const bool skinned = UsesEmojiSkin();
    ::SetScrollInfo(hwnd_.Get(), SB_VERT, &info, !skinned);
    if (skinned) RedrawScrollBar();
}

void CandidateUI::RedrawScrollBar() const noexcept {
    if (!hwnd_ || (::GetWindowLongPtrW(hwnd_.Get(), GWL_STYLE) & WS_VSCROLL) == 0) return;
    if (!::RedrawWindow(hwnd_.Get(), nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_NOCHILDREN)) {
        QIQI_LOG_WARN("CandidateUI::RedrawWindow(scrollbar) failed (error={})", ::GetLastError());
    }
}

void CandidateUI::ScrollContent(int position) {
    const int next = std::clamp(position, 0, std::max(0, content_height_ - popup_height_));
    if (scroll_offset_ == next) return;
    scroll_offset_ = next;
    UpdateScrollBar();
    if (hwnd_) ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
}

void CandidateUI::RefreshPopupLayout(UINT dpi) {
    const ComPtr<CandidateUI> keep_alive(this);
    HideEmojiTabTooltip();
    const auto defer_presentation = [this]() {
        has_unobstructed_layout_ = false;
        CloseAccessibilityMenu();
        if (hwnd_) {
            ::ShowWindow(hwnd_.Get(), SW_HIDE);
            NotifyPopupWindowState(hwnd_.Get());
        }
        is_shown_ = FALSE;
    };
    const bool preserve_user_position =
        emoji_search_ && emoji_user_positioned_;
    const POINT preferred_position = popup_pos_;
    const POINT anchor = preserve_user_position
        ? preferred_position
        : text_rect_
            ? POINT{text_rect_->left, text_rect_->bottom + kCaretGapPx}
            : popup_pos_;
    const MonitorMetrics mon = QueryMonitorForPoint(anchor, hwnd_.Get());
    const detail::CandidateLayoutRegions regions =
        detail::SubtractCandidateOcclusion(mon.work_area, input_pane_occlusion_);
    if (regions.count == 0) {
        defer_presentation();
        QIQI_LOG_WARN(
            "CandidatePositionPopup: input pane covers the monitor work area; candidate presentation deferred");
        return;
    }
    has_unobstructed_layout_ = true;
    available_width_ = std::max(1L, mon.work_area.right - mon.work_area.left);
    available_height_ = std::max(1L, mon.work_area.bottom - mon.work_area.top);
    UpdateDpiAndFont(dpi > 0 ? dpi : mon.dpi);
    RecalculatePopupLayout();
    const RECT caret = text_rect_.value_or(RECT{anchor.x, anchor.y, anchor.x, anchor.y});
    const auto selected = detail::SelectCandidateLayoutRegion(
        regions, caret, popup_width_, popup_height_, kCaretGapPx);
    if (!selected.valid) {
        defer_presentation();
        QIQI_LOG_WARN("CandidatePositionPopup: no valid layout region remains");
        return;
    }
    const LONG region_width = std::max(1L, selected.area.right - selected.area.left);
    const LONG region_height = std::max(1L, selected.area.bottom - selected.area.top);
    if (available_width_ != region_width || available_height_ != region_height) {
        available_width_ = region_width;
        available_height_ = region_height;
        RecalculatePopupLayout();
    }
    popup_pos_ = preserve_user_position
        ? ClampPointToWorkArea(
            preferred_position, popup_width_, popup_height_, selected.area)
        : detail::PositionCandidateInLayoutRegion(
            selected.area, caret, popup_width_, popup_height_, kCaretGapPx);

    QIQI_LOG_DEBUG("CandidatePositionPopup(stage=move, rect=({}, {}, {}, {}), target=({}, {}), size={}x{}, dpi={}, has_window={}, shown={})",
                   caret.left, caret.top, caret.right, caret.bottom,
                   popup_pos_.x, popup_pos_.y, popup_width_, popup_height_, dpi_, hwnd_.Get() != nullptr, is_shown_ != FALSE);
    if (hwnd_) {
        const LONG_PTR style = ::GetWindowLongPtrW(hwnd_.Get(), GWL_STYLE);
        const LONG_PTR desired_style = content_height_ > popup_height_ ? style | WS_VSCROLL : style & ~WS_VSCROLL;
        UINT flags = SWP_NOACTIVATE | SWP_NOZORDER;
        if (style != desired_style) {
            ::SetLastError(ERROR_SUCCESS);
            if (!::SetWindowLongPtrW(hwnd_.Get(), GWL_STYLE, desired_style) &&
                ::GetLastError() != ERROR_SUCCESS) {
                QIQI_LOG_ERROR("CandidateUI::SetWindowLongPtrW(style) failed (error={})", ::GetLastError());
                return;
            }
            flags |= SWP_FRAMECHANGED;
        }
        RECT current{};
        if (::GetWindowRect(hwnd_.Get(), &current)) {
            if (current.left == popup_pos_.x && current.top == popup_pos_.y) flags |= SWP_NOMOVE;
            if (current.right - current.left == popup_width_ &&
                current.bottom - current.top == popup_height_) flags |= SWP_NOSIZE;
        } else {
            QIQI_LOG_WARN("CandidateUI::GetWindowRect failed (error={})", ::GetLastError());
        }
        const bool update_window = (flags & SWP_FRAMECHANGED) ||
            !(flags & SWP_NOMOVE) || !(flags & SWP_NOSIZE);
        if (update_window && !::SetWindowPos(hwnd_.Get(), nullptr, popup_pos_.x, popup_pos_.y,
                                            popup_width_, popup_height_, flags)) {
            QIQI_LOG_ERROR("CandidatePositionPopup::SetWindowPos failed (error={})", ::GetLastError());
        } else if (log::ShouldLog(log::Level::debug)) {
            RECT actual{};
            if (::GetWindowRect(hwnd_.Get(), &actual)) {
                QIQI_LOG_DEBUG("CandidatePositionPopup(stage=moved, rect=({}, {}, {}, {}))",
                               actual.left, actual.top, actual.right, actual.bottom);
            } else {
                QIQI_LOG_ERROR("CandidatePositionPopup::GetWindowRect failed (error={})", ::GetLastError());
            }
        }
        UpdateScrollBar();
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    }
    if (show_requested_ && !is_shown_) {
        std::ignore = Show(TRUE);
    }
}


} // namespace qiqi
