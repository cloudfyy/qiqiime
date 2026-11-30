// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi::dictdetail {

inline bool EraseWordFromCodeMap(
    std::map<uint32_t, std::vector<std::wstring>>& entries,
    uint32_t packed,
    std::wstring_view word) {
    if (const auto it = entries.find(packed); it != entries.end()) {
        const size_t removed = std::erase(it->second, word);
        if (it->second.empty()) {
            entries.erase(it);
        }
        return removed > 0;
    }
    return false;
}

inline bool ReplaceWordInCodeMap(
    std::map<uint32_t, std::vector<std::wstring>>& entries,
    uint32_t packed,
    std::wstring_view old_word,
    std::wstring_view new_word) {
    if (const auto it = entries.find(packed); it != entries.end()) {
        const auto pos = std::find(it->second.begin(), it->second.end(), old_word);
        if (pos != it->second.end()) {
            if (std::find(it->second.begin(), it->second.end(), new_word) == it->second.end()) {
                *pos = std::wstring(new_word);
            } else {
                it->second.erase(pos);
            }
            return true;
        }
    }
    return false;
}

} // namespace qiqi::dictdetail
