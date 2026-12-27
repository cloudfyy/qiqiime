// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include "common/ui/uiutil.h"
#include "ime/ui/candobj.h"

namespace qiqi::test::candidate_cases {

inline COLORREF PaintWindowPixel(HWND window, POINT point, int width, int height,
    UINT message = WM_PRINTCLIENT, LPARAM flags = PRF_CLIENT) {
    const ScopedWindowDC screen(nullptr);
    const ScopedMemoryDC dc(
        ::CreateCompatibleDC(
            screen.Get()));
    const ScopedGdiHandle<HBITMAP>
        bitmap(
            ::CreateCompatibleBitmap(
                screen.Get(),
                width,
                height));
    QIQI_TEST_CHECK(
        screen &&
        dc &&
        bitmap);
    const ScopedSelectObject selected(
        dc.Get(),
        bitmap.Get());
    QIQI_TEST_CHECK(selected);
    static_cast<void>(
        ::SendMessageW(
            window,
            message,
            reinterpret_cast<WPARAM>(
                dc.Get()),
            flags));
    return ::GetPixel(
        dc.Get(),
        point.x,
        point.y);
}

inline COLORREF PaintCandidatePixel(const CandidateUI& ui, POINT point) {
    return PaintWindowPixel(ui.WindowHandle(), point, ui.CurrentWidth(), ui.CurrentHeight());
}

} // namespace qiqi::test::candidate_cases
