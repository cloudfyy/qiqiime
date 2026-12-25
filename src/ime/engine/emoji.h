// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {

class PinyinIndex;

enum class EmojiGroup {
    Smileys,
    People,
    Animals,
    Food,
    Travel,
    Activities,
    Objects,
    Symbols,
    Flags,
};

struct EmojiEntry {
    std::wstring sequence;
    EmojiGroup group;
    std::wstring english_name;
    std::wstring chinese_name;
};

class EmojiCatalog final {
public:
    HRESULT OpenBundled() noexcept;
    HRESULT Load(std::string_view bytes, const PinyinIndex& pinyin) noexcept;

    const EmojiEntry& At(size_t index) const noexcept;
    std::vector<size_t> Search(
        std::wstring_view query, std::optional<EmojiGroup> group = std::nullopt) const;

private:
    struct Record {
        EmojiEntry entry;
        std::wstring english_keys;
        std::wstring chinese_keys;
        std::wstring pinyin_keys;
    };

    std::vector<Record> records_;
    std::vector<size_t> common_;
};

} // namespace qiqi
