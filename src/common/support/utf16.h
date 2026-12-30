// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <gsl/gsl>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi::utf16 {

namespace detail {
inline constexpr uint32_t kFirstSupplementaryScalar = 0x10000u;
inline constexpr uint32_t kSurrogateRangeSize = HIGH_SURROGATE_END - HIGH_SURROGATE_START + 1u;
} // namespace detail

constexpr size_t LeadingUtf16CodepointUnits(std::wstring_view text) noexcept {
    if (text.empty()) return 0;
    return text.size() >= 2 && IS_HIGH_SURROGATE(text.front()) && IS_LOW_SURROGATE(gsl::at(text, 1)) ? 2u : 1u;
}

constexpr bool IsSingleUtf16Codepoint(std::wstring_view text) noexcept {
    const size_t units = LeadingUtf16CodepointUnits(text);
    return text.size() == units &&
        (units == 2 || (units == 1 && !IS_HIGH_SURROGATE(text.front()) && !IS_LOW_SURROGATE(text.front())));
}

constexpr uint32_t SingleUtf16Scalar(std::wstring_view text) noexcept {
    if (!IsSingleUtf16Codepoint(text)) return 0;
    const uint32_t first = text.front();
    if (text.size() == 1) return first;
    const uint32_t second = gsl::at(text, 1);
    return detail::kFirstSupplementaryScalar +
        (first - HIGH_SURROGATE_START) * detail::kSurrogateRangeSize + (second - LOW_SURROGATE_START);
}

inline std::wstring ScalarText(uint32_t value) {
    if (value < detail::kFirstSupplementaryScalar) return std::wstring(1, gsl::narrow_cast<wchar_t>(value));
    const uint32_t offset = value - detail::kFirstSupplementaryScalar;
    return {gsl::narrow_cast<wchar_t>(HIGH_SURROGATE_START + offset / detail::kSurrogateRangeSize),
        gsl::narrow_cast<wchar_t>(LOW_SURROGATE_START + offset % detail::kSurrogateRangeSize)};
}

inline std::vector<std::wstring_view> SplitUtf16Codepoints(std::wstring_view text) {
    std::vector<std::wstring_view> chars;
    while (!text.empty()) {
        const size_t units = LeadingUtf16CodepointUnits(text);
        chars.push_back(text.substr(0, units));
        text.remove_prefix(units);
    }
    return chars;
}

} // namespace qiqi::utf16
