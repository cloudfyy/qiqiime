// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <gsl/gsl>

#include "common/sync/changesync.h"
#include "common/storage/dictimports.h"
#include "ime/engine/charset.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {
class FullCodeIndex;
}

namespace qiqi::dictdetail {

inline constexpr size_t kMaxDeltaWordChars = sync::Channel::kMaxPayloadBytes / sizeof(uint16_t);
inline constexpr int
    kMaxSyncPublishAttempts =
    sync::kMaxPublishAttempts;
inline constexpr size_t kMaxIncrementalDictDiffOperations = 16;

struct SourceMeta {
    uint64_t size = 0;
    uint64_t mtime = 0;
    uint64_t hash = 0;
};

struct DictDiffOp {
    sync::Operation op = sync::Operation::Add;
    uint32_t packed_code = 0;
    std::wstring word;
};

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
    return text.size() == 1 ? first :
        0x10000u + ((first - 0xD800u) << 10) + (gsl::at(text, 1) - 0xDC00u);
}

inline std::wstring ScalarText(uint32_t value) {
    if (value <= 0xFFFFu) return std::wstring(1, gsl::narrow_cast<wchar_t>(value));
    value -= 0x10000u;
    return {gsl::narrow_cast<wchar_t>(0xD800u + (value >> 10)),
        gsl::narrow_cast<wchar_t>(0xDC00u + (value & 0x3FFu))};
}

std::vector<std::wstring_view> SplitUtf16Codepoints(std::wstring_view text);

bool MatchesFullWubiCode(const FullCodeIndex& index, uint32_t packed_code, std::wstring_view word);

constexpr bool AllowsCandidateWord(
    std::wstring_view word, bool single_character_only) noexcept {
    return !single_character_only || IsSingleUtf16Codepoint(word);
}

inline bool AllowsCandidateWord(
    std::wstring_view word,
    bool single_character_only,
    CharacterSetFilter character_set,
    const CharacterSetIndex* index) noexcept {
    if (!AllowsCandidateWord(
            word, single_character_only)) {
        return false;
    }
    if (character_set ==
        CharacterSetFilter::AllUnicode) {
        return true;
    }
    Expects(index != nullptr);
    return index->Allows(word, character_set);
}

inline bool AllowsExactCandidate(
    uint32_t packed_code,
    std::wstring_view word,
    bool single_character_only,
    const FullCodeIndex* full_codes) {
    return AllowsCandidateWord(word, single_character_only) &&
        (!full_codes || MatchesFullWubiCode(
            *full_codes, packed_code, word));
}

inline bool AllowsExactCandidate(
    uint32_t packed_code,
    std::wstring_view word,
    bool single_character_only,
    const FullCodeIndex* full_codes,
    CharacterSetFilter character_set,
    const CharacterSetIndex* character_set_index) {
    return AllowsCandidateWord(
               word,
               single_character_only,
               character_set,
               character_set_index) &&
        (!full_codes || MatchesFullWubiCode(
            *full_codes, packed_code, word));
}

std::vector<uint8_t> EncodeDictEntryDelta(
    uint32_t packed_code, std::wstring_view word, std::wstring_view new_word = {});

bool DecodeDictEntryDelta(
    const sync::Change& change,
    uint32_t& out_packed_code,
    std::wstring& out_word,
    std::wstring& out_new_word);

std::vector<uint8_t> EncodePhraseFreqSnapshot(
    const std::map<uint32_t, std::vector<std::wstring>>& promoted_phrases);

void FilterMultiCharacterPhrasesOnly(
    std::map<uint32_t, std::vector<std::wstring>>& entries);

bool DecodePhraseFreqSnapshot(
    std::span<const uint8_t> bytes,
    std::map<uint32_t, std::vector<std::wstring>>& out_promoted);

void PromotePhraseInMap(
    std::map<uint32_t, std::vector<std::wstring>>& promoted_phrases,
    uint32_t packed_code,
    std::wstring_view word);

std::string SerializeDictEntriesToUtf8(
    const std::map<uint32_t, std::vector<std::wstring>>& entries);

HRESULT ReadDictEntriesFromFileResult(
    const std::filesystem::path& file_path,
    std::map<uint32_t, std::vector<std::wstring>>& out_entries,
    std::string* out_raw_utf8 = nullptr,
    bool allow_missing = true);

bool ReadDictEntriesFromFile(
    const std::filesystem::path& file_path,
    std::map<uint32_t, std::vector<std::wstring>>& out_entries,
    std::string* out_raw_utf8 = nullptr);

HRESULT ReadUserDictionaryDocumentResult(
    const std::filesystem::path& path,
    dict_import::WordMap& entries,
    dict_import::State& imports);
HRESULT ValidatePrimaryDictionaryBytes(
    const std::filesystem::path& target,
    bool binary,
    std::span<const uint8_t> bytes);

void UpsertUserDictionaryToken(dict_import::WordMap& entries, uint32_t code, std::wstring_view token);

bool ReadSourceMeta(const std::filesystem::path& meta_path, SourceMeta& out_meta);
HRESULT WriteSourceMeta(const std::filesystem::path& meta_path, const SourceMeta& meta);
bool QueryFileSizeAndMtime(
    const std::filesystem::path& path, uint64_t& out_size, uint64_t& out_mtime) noexcept;
HRESULT WriteUpdatedUserDictFiles(
    const std::filesystem::path& dict_path,
    const std::filesystem::path& channel_dir,
    const std::map<uint32_t, std::vector<std::wstring>>& entries,
    const dict_import::State* imports = nullptr);

bool ComputeBoundedDictDiff(
    const std::map<uint32_t, std::vector<std::wstring>>& old_entries,
    const std::map<uint32_t, std::vector<std::wstring>>& new_entries,
    std::vector<DictDiffOp>& out_ops,
    size_t max_ops = kMaxIncrementalDictDiffOperations);

} // namespace qiqi::dictdetail
