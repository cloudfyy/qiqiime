// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/platform/fileutil.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {

struct WubiDecomposition {
    std::wstring roots;
    std::wstring taken_positions;
    std::wstring full_code;
    std::wstring short_code;
    std::wstring note;
    bool selected_roots_only = false;
    wchar_t identifier_key = L'\0';
};

class WubiDecompositionIndex final {
public:
    HRESULT Open(const std::filesystem::path& path) noexcept;
    static HRESULT AcquireBundled(std::shared_ptr<const WubiDecompositionIndex>& output) noexcept;
    // S_FALSE means no reviewed split. Misses and failures leave output unchanged.
    HRESULT Lookup(std::wstring_view character, WubiDecomposition& output) const noexcept;

private:
    struct Row {
        uint32_t scalar;
        uint32_t offset;
    };

    ReadOnlyFileMapping mapping_;
    std::vector<Row> rows_;
};

} // namespace qiqi
