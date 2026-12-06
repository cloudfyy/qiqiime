// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgtypes.h"

#include <gsl/gsl>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {

class ConversionIndex;
class CharacterSetIndex;
class DictionaryRuntime;
class FullCodeIndex;
class PinyinIndex;

inline constexpr uint64_t
    kCandidateScanBudget = 16'384;
inline constexpr uint64_t
    kCandidateTimeBudgetNs = 5'000'000;
inline constexpr uint64_t
    kCandidateBudgetCheckInterval = 64;
inline constexpr size_t
    kMaxCandidateResults = 50;
inline constexpr wchar_t
    kPinyinAnnotationOpen = L'〔';
inline constexpr wchar_t
    kPinyinAnnotationClose = L'〕';
inline constexpr std::wstring_view
    kPinyinAnnotationSeparator = L" / ";

using CandidateQueryClock =
    uint64_t (*)() noexcept;

inline uint64_t
CandidateQuerySteadyClockNanoseconds()
    noexcept {
    return gsl::narrow_cast<uint64_t>(
        std::chrono::duration_cast<
            std::chrono::nanoseconds>(
            std::chrono::steady_clock::
                    now()
                .time_since_epoch())
            .count());
}

struct CandidateQueryBudgetSettings {
    uint64_t max_scanned_entries =
        kCandidateScanBudget;
    uint64_t max_duration_ns =
        kCandidateTimeBudgetNs;
    uint64_t time_check_interval =
        kCandidateBudgetCheckInterval;
    CandidateQueryClock clock =
        &CandidateQuerySteadyClockNanoseconds;
};

struct CandidateQueryOptions {
    bool single_character_mode = false;
    bool full_code_practice = false;
    bool enable_code_completion = true;
    OutputConversion output_conversion = OutputConversion::Off;
    CharacterSetFilter character_set_filter =
        CharacterSetFilter::AllUnicode;
    const FullCodeIndex* full_code_index = nullptr;
    const ConversionIndex* conversion_index = nullptr;
    const CharacterSetIndex* character_set_index = nullptr;
    const PinyinIndex* pinyin_index = nullptr;
    bool show_pinyin_hint = false;
    CandidateQueryBudgetSettings budget{};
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
    ScanBudget,
    TimeBudget,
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

    bool Complete() const noexcept {
        return truncation ==
            CandidateTruncationReason::None;
    }
};

class CandidateQueryBudget final {
public:
    CandidateQueryBudget(
        CandidateQueryBudgetSettings settings,
        CandidateQueryStats& stats) noexcept;

    bool Checkpoint() noexcept;
    bool AllowScan() noexcept;
    bool Complete() const noexcept {
        return !stopped_;
    }
    void MarkCandidateLimit() noexcept;
    CandidateQueryStats& Stats() noexcept {
        return stats_;
    }

private:
    bool TimeExpired() noexcept;
    void Mark(
        CandidateTruncationReason reason)
        noexcept;

    CandidateQueryBudgetSettings settings_;
    CandidateQueryStats& stats_;
    uint64_t started_ns_ = 0;
    uint64_t checkpoint_count_ = 0;
    bool stopped_ = false;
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
    std::vector<std::wstring> LookupInputExact(
        uint32_t packed_code,
        CandidateQueryStats* stats = nullptr) const;
    std::wstring ConvertOutput(std::wstring_view text) const;

private:
    bool AllowsWord(
        std::wstring_view word)
        const noexcept;
    bool AllowsExactWord(
        uint32_t packed_code,
        std::wstring_view word,
        const FullCodeIndex* full_codes) const;
    CandidateSnapshot QueryImpl(
        std::wstring_view code,
        bool include_display_hints,
        bool convert_output,
        CandidateQueryStats* stats) const;
    CandidateSnapshot LookupExactSnapshot(
        uint32_t packed_code,
        const FullCodeIndex* full_codes,
        CandidateQueryBudget& budget) const;
    CandidateSnapshot ConvertSnapshot(
        CandidateSnapshot snapshot,
        CandidateQueryBudget& budget)
        const;
    CandidateSnapshot AnnotatePinyinSnapshot(
        CandidateSnapshot snapshot,
        const PinyinIndex& pinyin_index) const;

    const DictionaryRuntime& dictionary_;
    CandidateQueryOptions options_;
};

} // namespace qiqi
