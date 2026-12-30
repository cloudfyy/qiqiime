// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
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
    InputSymbols,
    Count,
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
    HRESULT LoadSymbols(std::string_view bytes, const PinyinIndex& pinyin) noexcept;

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

enum class EmojiKeyEffect { PassThrough, Unchanged, Update, Dismiss, Commit };

struct EmojiKeyResult {
    EmojiKeyEffect effect = EmojiKeyEffect::PassThrough;
    std::wstring_view sequence;
};

class EmojiSession final {
public:
    static constexpr size_t kColumns = 6;
    static constexpr size_t kPageSize = kColumns * 2;
    static constexpr size_t kMaxQueryLength = 64;

    explicit EmojiSession(const EmojiCatalog& catalog);

    std::wstring_view Query() const noexcept { return query_; }
    std::optional<EmojiGroup> Group() const noexcept { return group_; }
    size_t CurrentPage() const noexcept { return selected_ / kPageSize; }
    size_t SelectedInPage() const noexcept { return selected_ % kPageSize; }
    std::span<const size_t> Results() const noexcept { return matches_; }
    const EmojiEntry& AtResult(size_t index) const noexcept;
    const EmojiEntry* AtCell(size_t index) const noexcept;
    const EmojiEntry* Selected() const noexcept { return AtCell(SelectedInPage()); }
    bool Select(size_t index) noexcept;
    bool TurnPage(bool next) noexcept;
    void SetGroup(std::optional<EmojiGroup> group);

    static bool HandlesKey(uint32_t vk, bool shift) noexcept;
    EmojiKeyResult ProcessKey(uint32_t vk, bool shift, bool vertical_layout = false);

private:
    void ReplaceQuery(std::wstring query);

    const EmojiCatalog& catalog_;
    std::wstring query_;
    std::optional<EmojiGroup> group_;
    std::vector<size_t> matches_;
    size_t selected_ = 0;
};

} // namespace qiqi
