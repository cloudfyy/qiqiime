// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/ui/a11y.h"

#include <initguid.h>
#include <oleacc.h>
#include <wrl/client.h>
#include <bit>

namespace qiqi {

HRESULT SetWindowAccessibilityProperties(
    HWND window,
    const WindowAccessibilityProperties& properties) noexcept {
    if (!window || !::IsWindow(window)) {
        return HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
    }
    if (!properties.name &&
        !properties.help &&
        !properties.keyboard_shortcut) {
        return E_INVALIDARG;
    }
    Microsoft::WRL::ComPtr<IAccPropServices> services;
    HRESULT result = ::CoCreateInstance(
        CLSID_AccPropServices,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&services));
    if (FAILED(result)) return result;
    const auto set = [&](
        MSAAPROPID property,
        const wchar_t* text) noexcept {
        if (!text) return;
        const HRESULT applied =
            services->SetHwndPropStr(
                window,
                std::bit_cast<DWORD>(
                    OBJID_CLIENT),
                std::bit_cast<DWORD>(
                    CHILDID_SELF),
                property,
                text);
        if (SUCCEEDED(result)) result = applied;
    };
    set(PROPID_ACC_NAME, properties.name);
    set(PROPID_ACC_HELP, properties.help);
    set(
        PROPID_ACC_KEYBOARDSHORTCUT,
        properties.keyboard_shortcut);
    return result;
}

} // namespace qiqi
