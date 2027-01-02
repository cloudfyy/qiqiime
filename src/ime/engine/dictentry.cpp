// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictruntime.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/builtindict.h"
#include "ime/engine/fullcode.h"
#include "common/log/logger.h"
#include "common/platform/appcontainer.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace qiqi {

using dictdetail::SplitUtf16Codepoints;

bool DictionaryStore::IsEntryRemoved(uint32_t packed_code, std::wstring_view word) const {
    return dictionary_state_.IsEntryRemoved(packed_code, word);
}

void DictionaryStore::SwapDictionaryState(DictionaryState& other) noexcept {
    dictionary_state_.Swap(other);
}

void DictionaryStore::AddEntry(std::wstring_view code, std::wstring_view word) {
    dictionary_state_.AddEntry(code, word);
}

bool DictionaryStore::RemoveEntry(std::wstring_view code, std::wstring_view word) {
    return dictionary_state_.RemoveEntry(code, word);
}

void DictionaryStore::PinEntry(std::wstring_view code, std::wstring_view word) {
    dictionary_state_.PinEntry(code, word);
}

bool DictionaryStore::UnpinEntry(std::wstring_view code, std::wstring_view word) {
    return dictionary_state_.UnpinEntry(code, word);
}

void DictionaryStore::BlockEntry(std::wstring_view code, std::wstring_view word) {
    dictionary_state_.BlockEntry(code, word);
}

bool DictionaryStore::UnblockEntry(std::wstring_view code, std::wstring_view word) {
    return dictionary_state_.UnblockEntry(code, word);
}

bool DictionaryStore::ModifyEntry(std::wstring_view code, std::wstring_view old_word, std::wstring_view new_word) {
    return dictionary_state_.ModifyEntry(code, old_word, new_word);
}

std::wstring DictionaryRuntime::LookupCharacterCode(std::wstring_view ch) const {
    if (ch.empty()) {
        return {};
    }
    std::wstring best;
    for (const auto& mapped : dictionary_state_.ActiveDictionaries()) {
        std::wstring code = mapped->FindLongestCodeForWord(ch);
        if (code.size() > best.size()) {
            best = std::move(code);
            if (best.size() >= kMaxCodeLength) {
                return best;
            }
        }
    }
    for (const auto& [packed, words] : dictionary_state_.UserEntries()) {
        if (std::find(words.begin(), words.end(), ch) != words.end()) {
            std::wstring code = UnpackWubiCode(packed);
            if (code.size() > best.size()) {
                best = std::move(code);
            }
        }
    }
    for (const auto& entry : kSortedBuiltinWubi86Dict) {
        if (entry.word == ch) {
            std::wstring code = UnpackWubiCode(entry.packed_code);
            if (code.size() > best.size()) {
                best = std::move(code);
            }
        }
    }
    return best;
}

namespace {

std::wstring EncodePhraseFromCodes(std::span<const std::wstring_view> chars, const auto& lookup_code) {
    if (chars.size() < 2) {
        return {};
    }

    const auto resolve_char_code = [&lookup_code](std::wstring_view ch) {
        auto c = lookup_code(ch);
        if (c.size() == 1) {
            c.push_back(c.front());
        }
        return c;
    };

    if (chars.size() == 2) {
        const std::wstring c1 = resolve_char_code(gsl::at(chars, 0));
        const std::wstring c2 = resolve_char_code(gsl::at(chars, 1));
        if (c1.size() < 2 || c2.size() < 2) {
            return {};
        }
        return std::wstring(c1.substr(0, 2)) + std::wstring(c2.substr(0, 2));
    }

    if (chars.size() == 3) {
        const std::wstring c1 = resolve_char_code(gsl::at(chars, 0));
        const std::wstring c2 = resolve_char_code(gsl::at(chars, 1));
        const std::wstring c3 = resolve_char_code(gsl::at(chars, 2));
        if (c1.empty() || c2.empty() || c3.size() < 2) {
            return {};
        }
        std::wstring res;
        res.push_back(c1.front());
        res.push_back(c2.front());
        res.append(c3.substr(0, 2));
        return res;
    }

    const std::wstring c1 = resolve_char_code(gsl::at(chars, 0));
    const std::wstring c2 = resolve_char_code(gsl::at(chars, 1));
    const std::wstring c3 = resolve_char_code(gsl::at(chars, 2));
    const std::wstring c_last = resolve_char_code(chars.back());
    if (c1.empty() || c2.empty() || c3.empty() || c_last.empty()) {
        return {};
    }
    return {c1.front(), c2.front(), c3.front(), c_last.front()};
}

} // namespace

std::wstring DictionaryRuntime::EncodePhraseWubi86(std::wstring_view phrase) const {
    const auto characters = SplitUtf16Codepoints(phrase);
    return EncodePhraseFromCodes(characters, [this](std::wstring_view character) {
        return LookupCharacterCode(character);
    });
}

bool dictdetail::MatchesFullWubiCode(const FullCodeIndex& index, uint32_t packed_code, std::wstring_view word) {
    if (packed_code == 0) return false;
    if (IsSingleUtf16Codepoint(word)) return packed_code == index.CharacterCode(word);
    if ((packed_code & 0xFFu) == 0) return false; // The Wubi 86 phrase rule produces four keys.
    const auto characters = SplitUtf16Codepoints(word);
    if (std::ranges::any_of(characters, [&index](std::wstring_view character) noexcept {
            return index.CharacterCode(character) == 0;
        })) return false;
    return packed_code == PackWubiCode(EncodePhraseFromCodes(characters, [&index](std::wstring_view character) {
        return UnpackWubiCode(index.CharacterCode(character));
    }));
}

bool DictionaryRuntime::AddUserPhrase(std::wstring_view phrase, const std::filesystem::path& user_dict_path) {
    const std::wstring code = EncodePhraseWubi86(phrase);
    if (code.empty()) {
        return false;
    }
    if (!AddUserEntry(code, phrase, user_dict_path)) {
        return false;
    }
    QIQI_LOG_CAT_INFO(log::Keyword::Dictionary, "Added user phrase (length={})", SplitUtf16Codepoints(phrase).size());
    return true;
}

HRESULT DictionaryRuntime::QueueUserPhrase(std::wstring_view phrase, const trace::Context& persistence_trace) {
    if (data_write_policy_ == DataWritePolicy::DisabledByPreference) return kRestrictedAppPersistenceDisabled;
    // The restricted relay accepts ordering edits, not clipboard word creation.
    if (IsProcessAppContainer()) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    if (!DataBrokerEnabled() && user_dict_path_.empty()) return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    const auto packed = PackWubiCode(EncodePhraseWubi86(phrase));
    if (packed == 0) return E_INVALIDARG;
    return QueueUserDictionaryMutation({
        .kind = data::Kind::UserDictionary,
        .operation = data::Operation::Add,
        .packed_code = packed,
        .word = std::wstring(phrase),
    }, persistence_trace, true);
}

} // namespace qiqi
