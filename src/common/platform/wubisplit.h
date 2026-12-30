// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/platform/runtimedata.h"

#include <cstdint>
#include <memory>
#include <ranges>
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
    bool formed_root = false;
    std::wstring stroke_keys;
};

class WubiDecompositionIndex final {
public:
    HRESULT Open(const std::filesystem::path& path) noexcept;
    HRESULT OpenBundled() noexcept;
    static HRESULT AcquireBundled(std::shared_ptr<const WubiDecompositionIndex>& output) noexcept;
    // S_FALSE means no reviewed split. Misses and failures leave output unchanged.
    HRESULT Lookup(std::wstring_view character, WubiDecomposition& output) const noexcept;
    uint64_t Fingerprint() const noexcept;

    // Enumerates the characters in table order without decoding the rows.
    auto Scalars() const noexcept {
        return std::views::transform(rows_, [](const Row& row) noexcept { return row.scalar; });
    }

private:
    struct Row {
        uint32_t scalar;
        uint32_t offset;
    };

    HRESULT OpenSource(const std::filesystem::path* path) noexcept;
    RuntimeDataMapping mapping_;
    std::vector<Row> rows_;
};

} // namespace qiqi
