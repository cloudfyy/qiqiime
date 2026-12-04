// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/engine.h"
#include "ime/engine/candidatequery.h"
#include "ime/engine/dictdetail.h"
#include "common/log/metric.h"

#include <algorithm>
#include <bit>
#include <utility>
#include <vector>

namespace qiqi {

std::wstring_view WubiMappedDict::GetWordView(const DictWordSlice& slice) const noexcept {
    if (gsl::narrow_cast<size_t>(slice.char_offset) + slice.char_length > char_pool_.size()) {
        return {};
    }
    const auto sub = char_pool_.subspan(slice.char_offset, slice.char_length);
    return std::wstring_view(sub.data(), sub.size());
}

bool WubiMappedDict::AppendWordsForCodeEntry(
    const DictCodeIndex& entry,
    std::vector<std::wstring>& out_words,
    size_t max_results,
    bool single_character_only,
    const FullCodeIndex* full_codes,
    uint64_t* scanned_entries) const {
    const size_t end_idx = std::min<size_t>(
        gsl::narrow_cast<size_t>(entry.first_word_idx) + entry.word_count, word_slices_.size());
    for (size_t i = entry.first_word_idx; i < end_idx; ++i) {
        if (scanned_entries) {
            ++*scanned_entries;
        }
        const std::wstring_view word = GetWordView(gsl::at(word_slices_, i));
        if (!word.empty() && dictdetail::AllowsExactCandidate(
                entry.packed_code, word, single_character_only, full_codes)) {
            AppendUniqueWord(out_words, word);
            if (out_words.size() >= max_results) {
                return true;
            }
        }
    }
    return false;
}

void WubiMappedDict::LookupExact(
    uint32_t packed_code, std::vector<std::wstring>& out_words,
    bool single_character_only,
    const FullCodeIndex* full_codes,
    uint64_t* scanned_entries) const {
    if (packed_code == 0 || code_index_.empty()) {
        return;
    }
    const auto it = std::lower_bound(
        code_index_.begin(),
        code_index_.end(),
        packed_code,
        [](const DictCodeIndex& entry, uint32_t code) noexcept {
            return entry.packed_code < code;
        });
    if (it == code_index_.end() || it->packed_code != packed_code) {
        return;
    }
    AppendWordsForCodeEntry(
        *it,
        out_words,
        SIZE_MAX,
        single_character_only,
        full_codes,
        scanned_entries);
}

void WubiMappedDict::LookupPrefix(
    uint32_t exact_code,
    uint32_t prefix_lo,
    uint32_t prefix_hi,
    std::vector<std::wstring>& out_words,
    size_t max_results,
    std::wstring_view typed_prefix,
    std::vector<std::wstring>* out_display_labels,
    bool single_character_only,
    uint64_t* scanned_entries) const {
    if (prefix_lo == 0 || code_index_.empty() || out_words.size() >= max_results) {
        return;
    }
    auto it = std::lower_bound(
        code_index_.begin(),
        code_index_.end(),
        prefix_lo,
        [](const DictCodeIndex& entry, uint32_t code) noexcept {
            return entry.packed_code < code;
        });

    for (; it != code_index_.end() && it->packed_code <= prefix_hi; ++it) {
        if (it->packed_code == exact_code) {
            continue;
        }
        const size_t prev_count = out_words.size();
        const bool reached_cap =
            AppendWordsForCodeEntry(
                *it,
                out_words,
                max_results,
                single_character_only,
                nullptr,
                scanned_entries);
        if (out_display_labels && out_words.size() > prev_count) {
            const std::wstring code_str = UnpackWubiCode(it->packed_code);
            const std::wstring_view suffix = (code_str.size() > typed_prefix.size())
                ? std::wstring_view(code_str).substr(typed_prefix.size())
                : std::wstring_view(code_str);
            for (size_t idx = prev_count; idx < out_words.size(); ++idx) {
                out_display_labels->push_back(
                    gsl::at(out_words, idx) + L"(~" + std::wstring(suffix) + L")");
            }
        }
        if (reached_cap) {
            return;
        }
    }
}

void WubiMappedDict::LookupWildcard(
    std::wstring_view pattern,
    std::vector<std::wstring>& out_words,
    size_t max_results,
    std::vector<std::wstring>* out_display_labels,
    bool single_character_only,
    uint64_t* scanned_entries) const {
    if (pattern.empty() || code_index_.empty() || out_words.size() >= max_results) {
        return;
    }

    uint32_t lo = 0;
    uint32_t hi = 0xFFFFFFFFu;
    if (pattern.front() != L'z' && pattern.front() != L'Z') {
        const std::wstring_view first_char = pattern.substr(0, 1);
        lo = PackWubiCode(first_char);
        hi = PackWubiPrefixUpperBound(first_char);
    }

    auto it = std::lower_bound(
        code_index_.begin(),
        code_index_.end(),
        lo,
        [](const DictCodeIndex& entry, uint32_t code) noexcept {
            return entry.packed_code < code;
        });

    for (; it != code_index_.end() && it->packed_code <= hi; ++it) {
        if (!MatchesWildcardPattern(it->packed_code, pattern)) {
            continue;
        }
        const size_t prev_count = out_words.size();
        const bool reached_cap =
            AppendWordsForCodeEntry(
                *it,
                out_words,
                max_results,
                single_character_only,
                nullptr,
                scanned_entries);
        if (out_display_labels && out_words.size() > prev_count) {
            const std::wstring code_str = UnpackWubiCode(it->packed_code);
            for (size_t idx = prev_count; idx < out_words.size(); ++idx) {
                out_display_labels->push_back(gsl::at(out_words, idx) + L"(" + code_str + L")");
            }
        }
        if (reached_cap) {
            return;
        }
    }
}

std::wstring WubiMappedDict::FindLongestCodeForWord(std::wstring_view word) const {
    if (word.empty() || code_index_.empty()) {
        return {};
    }
    if (const uint32_t scalar = dictdetail::SingleUtf16Scalar(word); scalar != 0) {
        return FindLongestCodeForCharacter(scalar);
    }
    std::wstring best_code;
    for (const auto& entry : code_index_) {
        const size_t end_idx = std::min<size_t>(
            static_cast<size_t>(entry.first_word_idx) + entry.word_count, word_slices_.size());
        for (size_t i = entry.first_word_idx; i < end_idx; ++i) {
            if (GetWordView(gsl::at(word_slices_, i)) == word) {
                std::wstring candidate = UnpackWubiCode(entry.packed_code);
                if (candidate.size() > best_code.size()) {
                    best_code = std::move(candidate);
                    if (best_code.size() >= 4) {
                        return best_code;
                    }
                }
                break;
            }
        }
    }
    return best_code;
}

std::wstring WubiMappedDict::FindLongestCodeForCharacter(uint32_t scalar) const {
    std::call_once(character_index_ready_, [this] {
        std::vector<CharacterCode> codes;
        ForEachEntry([&codes](uint32_t code, std::wstring_view word) {
            if (const uint32_t character = dictdetail::SingleUtf16Scalar(word); character != 0) {
                codes.push_back({character, code});
            }
        });
        std::ranges::sort(codes, [](const CharacterCode& left, const CharacterCode& right) noexcept {
            if (left.scalar != right.scalar) return left.scalar < right.scalar;
            const int left_padding = std::countr_zero(left.code) / 8;
            const int right_padding = std::countr_zero(right.code) / 8;
            return left_padding != right_padding ? left_padding < right_padding : left.code < right.code;
        });
        const auto duplicates = std::ranges::unique(codes, {}, &CharacterCode::scalar);
        codes.erase(duplicates.begin(), duplicates.end());
        character_codes_ = std::move(codes);
    });
    const auto found = std::ranges::lower_bound(character_codes_, scalar, {}, &CharacterCode::scalar);
    return found != character_codes_.end() && found->scalar == scalar ? UnpackWubiCode(found->code) : std::wstring{};
}

std::vector<std::wstring> WubiEngine::LookupExact(std::wstring_view code) const {
    return MakeCandidateQuery().LookupExact(code);
}

std::vector<std::wstring> WubiEngine::LookupInputExact(
    uint32_t packed,
    CandidateQueryStats* stats) const {
    return MakeCandidateQuery().LookupInputExact(
        packed, stats);
}

std::vector<std::wstring> WubiEngine::LookupCandidates(
    std::wstring_view code, std::vector<std::wstring>* out_display_labels) const {
    const auto query =
        MakeCandidateQuery();
    CandidateQueryStats stats;
    metrics::Scope metric(
        metrics::Metric::CandidateQuery,
        metric_service_id_,
        CandidateMetricMode(
            query.Kind(code)),
        metric_parent_operation_id_ != 0
            ? metrics::Source::KeyEvent
            : metrics::Source::
                  Unspecified,
        metric_parent_operation_id_);
    metric.SetActivity(
        metric_activity_id_);
    auto snapshot =
        query.QueryOriginal(
            code,
            out_display_labels != nullptr,
            &stats);
    last_query_stats_ = stats;
    metric.SetWork(
        CandidateMetricWork(stats));
    metric.SetOutcome(
        stats.Complete()
            ? metrics::Outcome::Success
            : metrics::Outcome::Incomplete);
    if (out_display_labels) {
        *out_display_labels = std::move(snapshot.display_candidates);
    }
    return std::move(snapshot.submitted_candidates);
}

} // namespace qiqi
