// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictstate.h"

#include "ime/engine/dict.h"
#include "ime/engine/dictmap.h"

#include <algorithm>
#include <utility>

namespace qiqi {

using dictdetail::EraseWordFromCodeMap;
using dictdetail::ReplaceWordInCodeMap;

bool DictionaryState::IsEntryRemoved(uint32_t packed_code, std::wstring_view word) const {
    if (const auto it = blocked_entries_.find(packed_code); it != blocked_entries_.end()) {
        return std::ranges::contains(it->second, word);
    }
    return false;
}

void DictionaryState::AddEntry(std::wstring_view code, std::wstring_view word) {
    if (word.empty()) return;
    if (word.starts_with(L'^')) {
        word.remove_prefix(1);
        PinEntry(code, word);
        return;
    }
    if (word.starts_with(L'!')) {
        word.remove_prefix(1);
        BlockEntry(code, word);
        return;
    }
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0) return;
    EraseWordFromCodeMap(blocked_entries_, packed, word);
    AppendUniqueWord(user_entries_[packed], word);
}

bool DictionaryState::RemoveEntry(std::wstring_view code, std::wstring_view word) {
    if (word.empty()) return false;
    if (word.starts_with(L'^')) {
        word.remove_prefix(1);
        return UnpinEntry(code, word);
    }
    if (word.starts_with(L'!')) {
        word.remove_prefix(1);
        return UnblockEntry(code, word);
    }
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0) return false;
    EraseWordFromCodeMap(user_entries_, packed, word);
    EraseWordFromCodeMap(pinned_entries_, packed, word);
    EraseWordFromCodeMap(promoted_phrases_, packed, word);
    return true;
}

bool DictionaryState::ModifyEntry(
    std::wstring_view code,
    std::wstring_view old_word,
    std::wstring_view new_word) {
    if (old_word.empty() || new_word.empty()) return false;
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0) return false;
    if (old_word == new_word) return true;
    if (ReplaceWordInCodeMap(user_entries_, packed, old_word, new_word)) {
        EraseWordFromCodeMap(blocked_entries_, packed, new_word);
        return true;
    }
    BlockEntry(code, old_word);
    AddEntry(code, new_word);
    return true;
}

void DictionaryState::PinEntry(std::wstring_view code, std::wstring_view word) {
    if (word.empty()) return;
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0) return;
    EraseWordFromCodeMap(blocked_entries_, packed, word);
    auto& list = pinned_entries_[packed];
    std::erase(list, word);
    list.insert(list.begin(), std::wstring(word));
    AppendUniqueWord(user_entries_[packed], word);
}

bool DictionaryState::UnpinEntry(std::wstring_view code, std::wstring_view word) {
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0 || word.empty()) return false;
    const bool removed = EraseWordFromCodeMap(pinned_entries_, packed, word);
    if (removed) {
        AppendUniqueWord(user_entries_[packed], word);
    }
    return removed;
}

void DictionaryState::BlockEntry(std::wstring_view code, std::wstring_view word) {
    if (word.empty()) return;
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0) return;
    EraseWordFromCodeMap(user_entries_, packed, word);
    EraseWordFromCodeMap(pinned_entries_, packed, word);
    EraseWordFromCodeMap(promoted_phrases_, packed, word);
    AppendUniqueWord(blocked_entries_[packed], word);
}

bool DictionaryState::UnblockEntry(std::wstring_view code, std::wstring_view word) {
    const uint32_t packed = PackWubiCode(code);
    if (packed == 0 || word.empty()) return false;
    return EraseWordFromCodeMap(blocked_entries_, packed, word);
}

void DictionaryState::ClearUserEntries() noexcept {
    user_entries_.clear();
    pinned_entries_.clear();
    blocked_entries_.clear();
}

void DictionaryState::ClearMappedDictionaries() noexcept {
    mapped_dictionaries_.clear();
    primary_dictionary_.reset();
    extra_dictionary_.reset();
}

void DictionaryState::Swap(DictionaryState& other) noexcept {
    user_entries_.swap(other.user_entries_);
    pinned_entries_.swap(other.pinned_entries_);
    blocked_entries_.swap(other.blocked_entries_);
    promoted_phrases_.swap(other.promoted_phrases_);
    mapped_dictionaries_.swap(other.mapped_dictionaries_);
    primary_dictionary_.swap(other.primary_dictionary_);
    extra_dictionary_.swap(other.extra_dictionary_);
}

} // namespace qiqi
