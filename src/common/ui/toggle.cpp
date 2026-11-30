// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/ui/controls.h"

#include "common/ui/paintutil.h"
#include "common/ui/uiutil.h"

#include <algorithm>
#include <array>
#include <cwchar>
#include <gsl/gsl>

namespace qiqi {
namespace {
constexpr size_t kToggleLabelCapacity = 128;
constexpr int kRadioOuterRadius = 8;
constexpr int kRadioCenterX = 10;
constexpr int kRadioInnerRadius = 4;
constexpr int kToggleRightInset = 6;
constexpr int kToggleTrackWidth = 36;
constexpr int kToggleTrackRadius = 9;
constexpr int kToggleKnobRadius = 6;
constexpr int kToggleLabelGap = 8;
constexpr int kToggleFocusPadding = 2;

bool UsesGdiToggleLayout(const FluentD2DThemeContext& d2d) noexcept {
    return !d2d.d2d_target || !d2d.fmt_body || d2d.appearance.system_high_contrast;
}
} // namespace

RECT FluentToggleBounds(const RECT& row, const FluentD2DThemeContext& d2d) noexcept {
    const int center = row.top + (row.bottom - row.top) / 2;
    if (UsesGdiToggleLayout(d2d)) {
        const int size = d2d.ScalePx(18);
        return RECT{row.left, center - size / 2, row.left + size, center - size / 2 + size};
    }
    const int right = row.right - d2d.ScalePx(kToggleRightInset);
    const int radius = d2d.ScalePx(kToggleTrackRadius);
    return RECT{right - d2d.ScalePx(kToggleTrackWidth), center - radius, right, center + radius};
}

int FluentToggleLabelInset(const FluentD2DThemeContext& d2d) noexcept {
    return d2d.ScalePx(UsesGdiToggleLayout(d2d) ? kFluentRadioTextInset : kFluentToggleTextInset);
}

void DrawFluentToggleOrRadioRow(
    const DRAWITEMSTRUCT& dis,
    const FluentD2DThemeContext& d2d,
    bool is_radio, const wchar_t* disabled_suffix) noexcept {
    if (!dis.hDC) {
        return;
    }
    const auto& palette = d2d.appearance.palette;
    const bool is_checked = (::SendMessageW(dis.hwndItem, BM_GETCHECK, 0, 0) == BST_CHECKED);
    const bool is_enabled = (::IsWindowEnabled(dis.hwndItem) != FALSE);
    const COLORREF text_color = is_enabled ? palette.text_primary : DisabledControlText(d2d);
    const bool gdi_layout = UsesGdiToggleLayout(d2d);
    const RECT toggle = is_radio ? RECT{} : FluentToggleBounds(dis.rcItem, d2d);
    RECT focus_bounds = dis.rcItem;
    if (!is_radio) {
        focus_bounds = toggle;
        const int padding = d2d.ScalePx(kToggleFocusPadding);
        ::InflateRect(&focus_bounds, padding, padding);
        ::IntersectRect(&focus_bounds, &focus_bounds, &dis.rcItem);
    }
    const bool show_focus = (dis.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS;
    const ScopedSaveDC saved(dis.hDC);
    if (!saved) {
        QIQI_LOG_WARN("Fluent toggle DC save failed");
        return;
    }
    const HFONT font = reinterpret_cast<HFONT>(::SendMessageW(dis.hwndItem, WM_GETFONT, 0, 0));
    const ScopedSelectObject selected_font(dis.hDC, font);
    if (font && !selected_font) {
        QIQI_LOG_WARN("Fluent toggle font selection failed");
        return;
    }
    ::SetTextColor(dis.hDC, text_color);
    ::SetBkMode(dis.hDC, TRANSPARENT);

    RECT label = dis.rcItem;
    label.left += is_radio ? d2d.ScalePx(kFluentRadioTextInset) : FluentToggleLabelInset(d2d);
    if (gdi_layout) {
        const auto background = paint::CreateThemeBrush(palette.surface_bg);
        const auto border = paint::CreateThemeBrush(text_color);
        if (background) ::FillRect(dis.hDC, &dis.rcItem, background.Get());
        RECT mark = toggle;
        if (is_radio) {
            const int size = d2d.ScalePx(18);
            mark = dis.rcItem;
            mark.right = mark.left + size;
            mark.top += std::max(0L, (mark.bottom - mark.top - size) / 2);
            mark.bottom = mark.top + size;
        }
        if (border && (is_enabled || !d2d.appearance.high_contrast)) ::FrameRect(dis.hDC, &mark, border.Get());
        if (is_checked) ::DrawTextW(dis.hDC, L"X", 1, &mark, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (show_focus) ::DrawFocusRect(dis.hDC, &focus_bounds);
    } else {
        const ScopedD2DDcDraw draw_guard(d2d.d2d_target.Get(), dis.hDC, dis.rcItem, nullptr, d2d.clip_controls_to_dc);
        if (!draw_guard) return;
        d2d.d2d_target->Clear(ColorRefToD2DColor(palette.surface_bg));

        const float h = static_cast<float>(dis.rcItem.bottom - dis.rcItem.top);
        const float w = static_cast<float>(dis.rcItem.right - dis.rcItem.left);
        const float cy = h * 0.5f;
        const auto accent_brush = CreateSolidBrush(
            d2d.d2d_target.Get(), ColorRefToD2DColor(is_enabled ? palette.text_accent : text_color));
        const auto border_brush = CreateSolidBrush(
            d2d.d2d_target.Get(), ColorRefToD2DColor(is_enabled ? palette.border_color : text_color));
        const auto knob_brush = CreateSolidBrush(
            d2d.d2d_target.Get(),
            ColorRefToD2DColor(!is_enabled ? text_color :
                (is_checked ? palette.selection_text : palette.text_secondary)));

        if (is_radio) {
            const float r_outer = d2d.ScaleF(kRadioOuterRadius);
            const D2D1_ELLIPSE outer = D2D1::Ellipse(D2D1::Point2F(d2d.ScaleF(kRadioCenterX), cy), r_outer, r_outer);
            if (is_checked && accent_brush) {
                d2d.d2d_target->FillEllipse(outer, accent_brush.Get());
                if (knob_brush) {
                    d2d.d2d_target->FillEllipse(
                        D2D1::Ellipse(D2D1::Point2F(d2d.ScaleF(kRadioCenterX), cy),
                                      d2d.ScaleF(kRadioInnerRadius), d2d.ScaleF(kRadioInnerRadius)), knob_brush.Get());
                }
            } else if (border_brush && (is_enabled || !d2d.appearance.high_contrast)) {
                d2d.d2d_target->DrawEllipse(outer, border_brush.Get(), 1.5f);
            }
            label.right -= d2d.ScalePx(kFluentToggleTextInset);
        } else {
            const float sw_right = static_cast<float>(toggle.right - dis.rcItem.left);
            const float sw_left = static_cast<float>(toggle.left - dis.rcItem.left);
            const float radius = d2d.ScaleF(kToggleTrackRadius);
            const D2D1_ROUNDED_RECT track = D2D1::RoundedRect(
                D2D1::RectF(sw_left, cy - radius, sw_right, cy + radius), radius, radius);
            if (is_checked && accent_brush) {
                d2d.d2d_target->FillRoundedRectangle(track, accent_brush.Get());
            } else if (border_brush && (is_enabled || !d2d.appearance.high_contrast)) {
                d2d.d2d_target->DrawRoundedRectangle(track, border_brush.Get(), 1.4f);
            }
            const float knob_x = is_checked ? sw_right - radius : sw_left + radius;
            if (knob_brush) {
                d2d.d2d_target->FillEllipse(
                    D2D1::Ellipse(D2D1::Point2F(knob_x, cy),
                                  d2d.ScaleF(kToggleKnobRadius), d2d.ScaleF(kToggleKnobRadius)), knob_brush.Get());
            }
            label.right = toggle.left - d2d.ScalePx(kToggleLabelGap);
        }
        if (show_focus) {
            const auto focus = CreateSolidBrush(d2d.d2d_target.Get(), ColorRefToD2DColor(palette.focus_color));
            if (focus) {
                if (is_radio) d2d.d2d_target->DrawRectangle(D2D1::RectF(1, 1, w - 1, h - 1), focus.Get(), 2);
                else d2d.d2d_target->DrawRoundedRectangle(D2D1::RoundedRect(
                    D2D1::RectF(static_cast<float>(focus_bounds.left - dis.rcItem.left),
                        static_cast<float>(focus_bounds.top - dis.rcItem.top),
                        static_cast<float>(focus_bounds.right - dis.rcItem.left),
                        static_cast<float>(focus_bounds.bottom - dis.rcItem.top)),
                    d2d.ScaleF(kToggleTrackRadius), d2d.ScaleF(kToggleTrackRadius)), focus.Get(), 2);
            }
        }
    }

    // Paint after Direct2D copies the indicator to the DC, using the same text metrics as Settings labels.
    std::array<wchar_t, kToggleLabelCapacity> label_text{};
    ::GetWindowTextW(dis.hwndItem, label_text.data(), gsl::narrow_cast<int>(label_text.size()));
    if (!is_enabled && d2d.appearance.high_contrast) paint::AppendDisabledSuffix(label_text, disabled_suffix);
    const int length = gsl::narrow_cast<int>(std::wcslen(label_text.data()));
    if (length == 0 || ::IsRectEmpty(&label)) return;
    constexpr UINT flags = DT_LEFT | DT_WORDBREAK | DT_NOPREFIX;
    RECT measured = label;
    const int height = ::DrawTextW(dis.hDC, label_text.data(), length, &measured, flags | DT_CALCRECT);
    if (height <= 0) {
        QIQI_LOG_WARN("Fluent toggle label measurement failed");
        return;
    }
    label.top += std::max(0L, (label.bottom - label.top - height) / 2);
    if (!::DrawTextW(dis.hDC, label_text.data(), length, &label, flags)) {
        QIQI_LOG_WARN("Fluent toggle label drawing failed");
    }
}

} // namespace qiqi
