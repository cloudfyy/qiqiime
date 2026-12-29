// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/RAII.h"

#include <winhttp.h>
#include <stop_token>
#include <string>
#include <string_view>

namespace qiqi::wubi_annotation {

inline constexpr size_t kMaxGlyphBytes = 128 * 1024;
inline constexpr wchar_t kOutlineRevision[] = L"68d10a4b21150cae5e1ebbd223eed289cf32d90c";

class OutlineDownload final {
public:
    HRESULT Read(std::wstring_view character, std::stop_token stop, std::string& output);

private:
    using Connection = ScopedHandle<NullHandleTraits<HINTERNET, &::WinHttpCloseHandle>>;
    Connection session_;
    Connection host_;
};

} // namespace qiqi::wubi_annotation
