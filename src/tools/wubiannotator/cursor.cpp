// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/internal.h"

#include "common/appearance/contrast.h"
#include "common/ui/uiutil.h"

#include <algorithm>
#include <cstdint>
#include <span>

namespace qiqi::wubi_annotation {
namespace {

HRESULT CreateRootCursor(UINT dpi, size_t root, ScopedCursor& cursor) noexcept {
    const int width = std::max(ScalePxByDpi(32, dpi), ::GetSystemMetricsForDpi(SM_CXCURSOR, dpi));
    const int height = std::max(ScalePxByDpi(32, dpi), ::GetSystemMetricsForDpi(SM_CYCURSOR, dpi));
    constexpr int grid = 16;
    const int unit = std::max(1, std::min(width, height) / grid);
    const POINT hotspot{5 * unit, 5 * unit};

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    ::SetLastError(ERROR_SUCCESS);
    const ScopedGdiHandle<HBITMAP> bitmap(::CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    if (!bitmap || !bits) return LastErrorToHResult();
    const size_t pixel_count = gsl::narrow_cast<size_t>(width) * gsl::narrow_cast<size_t>(height);
#pragma warning(suppress : 26490) // CreateDIBSection returns the storage for this 32-bit bitmap.
    const std::span pixels(static_cast<RGBQUAD*>(bits), pixel_count);
    std::ranges::fill(pixels, RGBQUAD{});
    const auto fill = [&](const RECT& rect, COLORREF color) noexcept {
        const RGBQUAD pixel{GetBValue(color), GetGValue(color), GetRValue(color), 255};
        for (LONG y = rect.top; y < rect.bottom; ++y) {
            for (LONG x = rect.left; x < rect.right; ++x) {
                gsl::at(pixels, gsl::narrow_cast<size_t>(y) * gsl::narrow_cast<size_t>(width) +
                    gsl::narrow_cast<size_t>(x)) = pixel;
            }
        }
    };
    constexpr auto white = RGB(255, 255, 255);
    const auto color = RootColor(root);
    const LONG half_line = unit / 2;
    fill({0, hotspot.y - half_line, 10 * unit, hotspot.y + half_line + 1}, color);
    fill({hotspot.x - half_line, 0, hotspot.x + half_line + 1, 10 * unit}, color);

    const size_t number = root + 1;
    const LONG left = number < 10 ? 9 * unit : 8 * unit;
    const LONG top = 9 * unit;
    const RECT badge{left, top, grid * unit, grid * unit};
    fill(badge, color);
    constexpr std::array<uint16_t, 10> digits{
        0b111'101'101'101'111, 0b010'110'010'010'111, 0b111'001'111'100'111, 0b111'001'111'001'111,
        0b101'101'111'001'001, 0b111'100'111'001'111, 0b111'100'111'101'111, 0b111'001'010'010'010,
        0b111'101'111'101'111, 0b111'101'111'001'111,
    };
    const auto draw_digit = [&](size_t digit, LONG x) noexcept {
        const auto pattern = gsl::at(digits, digit);
        for (int y = 0; y < 5; ++y) {
            for (int column = 0; column < 3; ++column) {
                if ((pattern & (1u << (14 - y * 3 - column))) == 0) continue;
                const LONG px = x + column * unit;
                const LONG py = top + (y + 1) * unit;
                fill({px, py, px + unit, py + unit}, white);
            }
        }
    };
    if (number >= 10) draw_digit(number / 10, left + unit);
    draw_digit(number % 10, number < 10 ? left + 2 * unit : left + 4 * unit);

    // The monochrome AND mask keeps the same transparent pixels when alpha is not used.
    struct MaskInfo {
        BITMAPINFOHEADER header;
        std::array<RGBQUAD, 2> colors;
    };
    MaskInfo mask_info{info.bmiHeader, {RGBQUAD{}, RGBQUAD{255, 255, 255, 0}}};
    mask_info.header.biBitCount = 1;
    void* mask_bits = nullptr;
    ::SetLastError(ERROR_SUCCESS);
#pragma warning(suppress : 26490) // A 1-bpp BITMAPINFO has a two-entry color table.
    const ScopedGdiHandle<HBITMAP> mask(::CreateDIBSection(nullptr, reinterpret_cast<const BITMAPINFO*>(&mask_info),
        DIB_RGB_COLORS, &mask_bits, nullptr, 0));
    if (!mask || !mask_bits) return LastErrorToHResult();
    const auto row_width = gsl::narrow_cast<size_t>(width);
    const size_t mask_stride = ((row_width + 31) / 32) * 4;
#pragma warning(suppress : 26490) // CreateDIBSection returns the storage for this DWORD-aligned mask.
    const std::span mask_pixels(static_cast<BYTE*>(mask_bits), mask_stride * gsl::narrow_cast<size_t>(height));
    std::ranges::fill(mask_pixels, BYTE{0});
    for (size_t i = 0; i < pixels.size(); ++i) {
        if (gsl::at(pixels, i).rgbReserved != 0) continue;
        const size_t x = i % row_width;
        gsl::at(mask_pixels, i / row_width * mask_stride + x / 8) |= gsl::narrow_cast<BYTE>(0x80u >> (x % 8));
    }

    ::SetLastError(ERROR_SUCCESS);
    ICONINFO icon{FALSE, gsl::narrow_cast<DWORD>(hotspot.x), gsl::narrow_cast<DWORD>(hotspot.y), mask.Get(), bitmap.Get()};
    cursor.Reset(::CreateIconIndirect(&icon));
    return cursor ? S_OK : LastErrorToHResult();
}

} // namespace

bool Window::SetCanvasCursor() noexcept {
    if (!CanChooseRoot() || IsHighContrastEnabled()) return false;
    if (root_cursor_dpi_ != dpi_ || root_cursor_index_ != root_) {
        ScopedCursor next;
        const HRESULT result = CreateRootCursor(dpi_, root_, next);
        if (!Success(result, "Wubi annotator create root cursor")) return false;
        ::SetCursor(next.Get());
        root_cursor_ = std::move(next);
        root_cursor_dpi_ = dpi_;
        root_cursor_index_ = root_;
    } else {
        ::SetCursor(root_cursor_.Get());
    }
    return true;
}

void Window::RefreshCanvasCursor() noexcept {
    if (!drawing_ || !::IsWindowVisible(drawing_)) return;
    POINT point{};
    if (!Success(::GetCursorPos(&point) ? S_OK : LastErrorToHResult(), "Wubi annotator query cursor position") ||
        ::WindowFromPoint(point) != drawing_) return;
    if (!SetCanvasCursor()) ::SetCursor(::LoadCursorW(nullptr, IDC_ARROW));
}

} // namespace qiqi::wubi_annotation
