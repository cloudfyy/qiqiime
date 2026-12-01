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

struct CandidateSnapshot {
    std::vector<std::wstring> original_candidates;
    std::vector<std::wstring> submitted_candidates;
    std::vector<std::wstring> display_candidates;
};

class CandidateQuery final {
public:
    CandidateQuery(
        const DictionaryRuntime& dictionary,
        CandidateQueryOptions options = {}) noexcept;

    CandidateSnapshot Query(std::wstring_view code, bool include_display_hints = false) const;
    CandidateSnapshot QueryOriginal(
        std::wstring_view code, bool include_display_hints = false) const;
    CandidateSnapshot QueryPinyin(
        std::wstring_view syllable, const PinyinIndex& index) const;

    std::vector<std::wstring> LookupExact(std::wstring_view code) const;
    std::vector<std::wstring> LookupInputExact(uint32_t packed_code) const;
    std::wstring ConvertOutput(std::wstring_view text) const;

private:
    CandidateSnapshot QueryImpl(
        std::wstring_view code, bool include_display_hints, bool convert_output) const;
    std::vector<std::wstring> LookupExact(
        uint32_t packed_code, const FullCodeIndex* full_codes) const;
    CandidateSnapshot ConvertSnapshot(CandidateSnapshot snapshot) const;

    const DictionaryRuntime& dictionary_;
    CandidateQueryOptions options_;
};

} // namespace qiqi
