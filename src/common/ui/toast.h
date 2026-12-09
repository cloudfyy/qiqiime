// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/guids.h"

#include <windows.h>
#include <string>
#include <string_view>

namespace qiqi {

enum class NativeToastStatus {
    Sent,
    Suppressed,
    Unsupported,
    Failed,
};

struct NativeToastResult {
    NativeToastStatus status;
    HRESULT result = S_OK;
};

using NativeToastSenderForTest =
    NativeToastResult (*)(std::wstring_view message) noexcept;

HRESULT BuildNativeToastXml(std::wstring_view message, std::wstring& xml) noexcept;
NativeToastResult TryShowNativeToast(
    std::wstring_view message,
    const wchar_t* application_id = kNativeToastAppUserModelId) noexcept;
NativeToastSenderForTest SetNativeToastSenderForTest(
    NativeToastSenderForTest sender) noexcept;

} // namespace qiqi
