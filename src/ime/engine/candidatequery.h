// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgtypes.h"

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
    std::vector<std::wstring> LookupExact(
        uint32_t packed_code,
        const FullCodeIndex* full_codes,
        CandidateQueryStats* stats) const;
    CandidateSnapshot ConvertSnapshot(
        CandidateSnapshot snapshot) const;

    const DictionaryRuntime& dictionary_;
    CandidateQueryOptions options_;
};

} // namespace qiqi
