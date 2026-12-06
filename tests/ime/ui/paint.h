// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include "common/ui/uiutil.h"
#include "ime/ui/candobj.h"

namespace qiqi::test::candidate_cases {

inline COLORREF PaintCandidatePixel(
    const CandidateUI& ui,
    POINT point) {
    const ScopedWindowDC screen(nullptr);
    const ScopedMemoryDC dc(
        ::CreateCompatibleDC(
            screen.Get()));
    const ScopedGdiHandle<HBITMAP>
        bitmap(
            ::CreateCompatibleBitmap(
                screen.Get(),
                ui.CurrentWidth(),
                ui.CurrentHeight()));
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
            ui.WindowHandle(),
            WM_PRINTCLIENT,
            reinterpret_cast<WPARAM>(
                dc.Get()),
            PRF_CLIENT));
    return ::GetPixel(
        dc.Get(),
        point.x,
        point.y);
}

} // namespace qiqi::test::candidate_cases
