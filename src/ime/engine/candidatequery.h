// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgtypes.h"

#include <gsl/gsl>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {

class ConversionIndex;
class DictionaryRuntime;
class FullCodeIndex;
class PinyinIndex;

struct CandidateQueryOptions {
    bool single_character_mode = false;
    bool full_code_practice = false;
    bool enable_code_completion = true;
    OutputConversion output_conversion = OutputConversion::Off;
    const FullCodeIndex* full_code_index = nullptr;
    const ConversionIndex* conversion_index = nullptr;
};

enum class CandidateQueryKind : uint8_t {
    Exact,
    Completion,
    Wildcard,
    ReverseLookup,
    MultiFilter,
};

enum class CandidateTruncationReason : uint8_t {
    None,
    CandidateLimit,
};

enum class CandidateSource : uint8_t {
    None,
    Pinned,
    UserDictionary,
    PrimaryDictionary,
    ExtraDictionary,
    MappedDictionary,
    BuiltinDictionary,
    Pinyin,
    TemporaryEnglish,
};

enum class CandidateOrderBasis : uint8_t {
    DictionaryOrder,
    Pinned,
    PromotedPhrase,
    ReverseLookup,
    Transient,
};

using CandidateSourceMask = uint16_t;

constexpr CandidateSourceMask CandidateSourceBit(
    CandidateSource source) noexcept {
    if (source == CandidateSource::None) {
        return 0;
    }
    const auto bit = static_cast<size_t>(source) - 1;
    return gsl::narrow_cast<CandidateSourceMask>(
        CandidateSourceMask{1} << bit);
}

struct CandidateIdentity {
    uint32_t packed_code = 0;
    uint16_t primary_source_index = 0;
    CandidateSourceMask sources = 0;
    CandidateSource primary_source = CandidateSource::None;
    CandidateOrderBasis order_basis =
        CandidateOrderBasis::DictionaryOrder;

    bool HasSource(CandidateSource source) const noexcept {
        return (sources & CandidateSourceBit(source)) != 0;
    }

    void AddSource(
        CandidateSource source,
        size_t source_index = 0) noexcept {
        if (primary_source == CandidateSource::None) {
            primary_source = source;
            primary_source_index =
                gsl::narrow_cast<uint16_t>(source_index);
        }
        sources |= CandidateSourceBit(source);
    }
};

static_assert(
    sizeof(CandidateIdentity) <= 12,
    "Candidate identity must stay a compact per-item value.");

struct CandidateQueryStats {
    CandidateQueryKind kind =
        CandidateQueryKind::Exact;
    uint64_t scanned_entries = 0;
    uint64_t candidate_count = 0;
    uint64_t mapped_dictionary_hits = 0;
    CandidateTruncationReason truncation =
        CandidateTruncationReason::None;
};

struct CandidateSnapshot {
    std::vector<std::wstring> original_candidates;
    std::vector<std::wstring> submitted_candidates;
    std::vector<std::wstring> display_candidates;
    std::vector<CandidateIdentity> candidate_identities;
    CandidateQueryStats stats;
};

class CandidateQuery final {
public:
    CandidateQuery(
        const DictionaryRuntime& dictionary,
        CandidateQueryOptions options = {}) noexcept;

    CandidateSnapshot Query(
        std::wstring_view code,
        bool include_display_hints = false,
        CandidateQueryStats* stats = nullptr) const;
    CandidateSnapshot QueryOriginal(
        std::wstring_view code,
        bool include_display_hints = false,
        CandidateQueryStats* stats = nullptr) const;
    CandidateSnapshot QueryPinyin(
        std::wstring_view syllable,
        const PinyinIndex& index,
        CandidateQueryStats* stats = nullptr) const;
    CandidateQueryKind Kind(
        std::wstring_view code) const noexcept;

    std::vector<std::wstring> LookupExact(std::wstring_view code) const;
    std::vector<std::wstring> LookupInputExact(uint32_t packed_code) const;
    std::wstring ConvertOutput(std::wstring_view text) const;

private:
    CandidateSnapshot QueryImpl(
        std::wstring_view code,
        bool include_display_hints,
        bool convert_output,
        CandidateQueryStats* stats) const;
    CandidateSnapshot LookupExactSnapshot(
        uint32_t packed_code,
        const FullCodeIndex* full_codes,
        CandidateQueryStats* stats) const;
    CandidateSnapshot ConvertSnapshot(
        CandidateSnapshot snapshot) const;

    const DictionaryRuntime& dictionary_;
    CandidateQueryOptions options_;
};

} // namespace qiqi
