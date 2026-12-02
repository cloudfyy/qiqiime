// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

namespace qiqi {

struct WindowAccessibilityProperties {
    const wchar_t* name = nullptr;
    const wchar_t* help = nullptr;
    const wchar_t* keyboard_shortcut = nullptr;
};

HRESULT SetWindowAccessibilityProperties(
    HWND window,
    const WindowAccessibilityProperties& properties) noexcept;

} // namespace qiqi
