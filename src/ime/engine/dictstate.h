// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {

class WubiMappedDict;

class DictionaryState final {
public:
    using Entries = std::map<uint32_t, std::vector<std::wstring>>;
    using MappedDictionaries = std::vector<std::shared_ptr<const WubiMappedDict>>;

    bool IsEntryRemoved(uint32_t packed_code, std::wstring_view word) const;
    void AddEntry(std::wstring_view code, std::wstring_view word);
    bool RemoveEntry(std::wstring_view code, std::wstring_view word);
    bool ModifyEntry(std::wstring_view code, std::wstring_view old_word, std::wstring_view new_word);
    void PinEntry(std::wstring_view code, std::wstring_view word);
    bool UnpinEntry(std::wstring_view code, std::wstring_view word);
    void BlockEntry(std::wstring_view code, std::wstring_view word);
    bool UnblockEntry(std::wstring_view code, std::wstring_view word);

    void ClearUserEntries() noexcept;
    void ClearMappedDictionaries() noexcept;
    void Swap(DictionaryState& other) noexcept;

    Entries& UserEntries() noexcept { return user_entries_; }
    const Entries& UserEntries() const noexcept { return user_entries_; }
    Entries& PinnedEntries() noexcept { return pinned_entries_; }
    const Entries& PinnedEntries() const noexcept { return pinned_entries_; }
    Entries& BlockedEntries() noexcept { return blocked_entries_; }
    const Entries& BlockedEntries() const noexcept { return blocked_entries_; }
    Entries& PromotedPhrases() noexcept { return promoted_phrases_; }
    const Entries& PromotedPhrases() const noexcept { return promoted_phrases_; }

    MappedDictionaries& ActiveDictionaries() noexcept { return mapped_dictionaries_; }
    const MappedDictionaries& ActiveDictionaries() const noexcept { return mapped_dictionaries_; }
    std::shared_ptr<const WubiMappedDict>& PrimaryDictionary() noexcept { return primary_dictionary_; }
    const std::shared_ptr<const WubiMappedDict>& PrimaryDictionary() const noexcept {
        return primary_dictionary_;
    }
    std::shared_ptr<const WubiMappedDict>& ExtraDictionary() noexcept { return extra_dictionary_; }
    const std::shared_ptr<const WubiMappedDict>& ExtraDictionary() const noexcept {
        return extra_dictionary_;
    }

private:
    Entries user_entries_;
    Entries pinned_entries_;
    Entries blocked_entries_;
    Entries promoted_phrases_;
    MappedDictionaries mapped_dictionaries_;
    std::shared_ptr<const WubiMappedDict> primary_dictionary_;
    std::shared_ptr<const WubiMappedDict> extra_dictionary_;
};

} // namespace qiqi
