// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/candidatequery.h"

#include "ime/engine/builtindict.h"
#include "ime/engine/conversion.h"
#include "ime/engine/dictdetail.h"
#include "ime/engine/dictruntime.h"
#include "ime/engine/fullcode.h"
#include "ime/engine/pinyin.h"

#include <gsl/gsl>
#include <algorithm>
#include <utility>

namespace qiqi {

CandidateQuery::CandidateQuery(
    const DictionaryRuntime& dictionary,
    CandidateQueryOptions options) noexcept
    : dictionary_(dictionary), options_(options) {}

CandidateQueryKind
CandidateQuery::Kind(
    std::wstring_view code)
    const noexcept {
    if (options_.single_character_mode ||
        options_.full_code_practice) {
        return CandidateQueryKind::
            MultiFilter;
    }
    if (code.find(L'z') !=
            std::wstring_view::npos ||
        code.find(L'Z') !=
            std::wstring_view::npos) {
        return CandidateQueryKind::
            Wildcard;
    }
    return code.size() <
                       DictionaryRuntime::
                           kMaxCodeLength &&
                   options_
                       .enable_code_completion
        ? CandidateQueryKind::
              Completion
        : CandidateQueryKind::Exact;
}

CandidateSnapshot CandidateQuery::Query(
    std::wstring_view code,
    bool include_display_hints,
    CandidateQueryStats* stats) const {
    return QueryImpl(
        code,
        include_display_hints,
        true,
        stats);
}

CandidateSnapshot CandidateQuery::QueryOriginal(
    std::wstring_view code,
    bool include_display_hints,
    CandidateQueryStats* stats) const {
    return QueryImpl(
        code,
        include_display_hints,
        false,
        stats);
}

CandidateSnapshot CandidateQuery::QueryPinyin(
    std::wstring_view syllable,
    const PinyinIndex& index,
    CandidateQueryStats* stats) const {
    if (stats) {
        *stats = {};
        stats->kind =
            CandidateQueryKind::
                ReverseLookup;
    }
    CandidateSnapshot snapshot;
    snapshot.submitted_candidates =
        index.Lookup(
            syllable,
            stats
                ? &stats->scanned_entries
                : nullptr);
    snapshot.original_candidates = snapshot.submitted_candidates;
    snapshot.display_candidates.reserve(snapshot.submitted_candidates.size());
    for (const auto& candidate : snapshot.submitted_candidates) {
        const auto code = dictionary_.LookupCharacterCode(candidate);
        snapshot.display_candidates.push_back(
            candidate + L"(" + (code.empty() ? L"-" : code) + L")");
    }
    if (stats) {
        stats->candidate_count =
            snapshot
                .submitted_candidates
                .size();
        snapshot.stats = *stats;
    }
    return snapshot;
}

std::vector<std::wstring> CandidateQuery::LookupExact(std::wstring_view code) const {
    return LookupExact(
        PackWubiCode(code),
        nullptr,
        nullptr);
}

std::vector<std::wstring> CandidateQuery::LookupInputExact(uint32_t packed_code) const {
    Expects(!options_.full_code_practice || options_.full_code_index);
    return LookupExact(
        packed_code,
        options_.full_code_practice
            ? options_.full_code_index
            : nullptr,
        nullptr);
}

std::wstring CandidateQuery::ConvertOutput(std::wstring_view text) const {
    if (options_.output_conversion == OutputConversion::Off) {
        return std::wstring(text);
    }
    Expects(options_.conversion_index != nullptr);
    return options_.conversion_index->Convert(text, options_.output_conversion);
}

std::vector<std::wstring> CandidateQuery::LookupExact(
    uint32_t packed_code,
    const FullCodeIndex* full_codes,
    CandidateQueryStats* stats) const {
    if (packed_code == 0) {
        return {};
    }

    std::vector<std::wstring> results;
    const auto& state = dictionary_.State();
    const auto append_exact_word = [&](std::wstring_view word) {
        if (stats) {
            ++stats->scanned_entries;
        }
        if (dictdetail::AllowsExactCandidate(
                packed_code, word, options_.single_character_mode, full_codes) &&
            !state.IsEntryRemoved(packed_code, word)) {
            AppendUniqueWord(results, word);
        }
    };
    if (const auto pin_it = state.PinnedEntries().find(packed_code);
        pin_it != state.PinnedEntries().end()) {
        for (const auto& word : pin_it->second) {
            append_exact_word(word);
        }
    }
    const size_t pinned_count = results.size();

    for (const auto& mapped : state.ActiveDictionaries()) {
        if (stats) {
            ++stats
                ->mapped_dictionary_hits;
        }
        mapped->LookupExact(
            packed_code,
            results,
            options_.single_character_mode,
            full_codes,
            stats
                ? &stats->scanned_entries
                : nullptr);
    }
    if (!state.BlockedEntries().empty()) {
        std::erase_if(
            results,
            [&](const std::wstring& word) {
                return state.IsEntryRemoved(packed_code, word);
            });
    }
    if (const auto it = state.UserEntries().find(packed_code);
        it != state.UserEntries().end()) {
        for (const auto& word : it->second) {
            append_exact_word(word);
        }
    }
    for (const auto& entry : kSortedBuiltinWubi86Dict) {
        if (entry.packed_code == packed_code) {
            append_exact_word(entry.word);
        } else if (entry.packed_code > packed_code) {
            break;
        }
    }

    if (!options_.single_character_mode &&
        dictionary_.DynamicPhraseFreq() &&
        results.size() > pinned_count + 1) {
        if (const auto promoted = state.PromotedPhrases().find(packed_code);
            promoted != state.PromotedPhrases().end()) {
            std::vector<size_t> phrase_slots;
            std::vector<std::wstring> phrases;
            for (size_t i = pinned_count; i < results.size(); ++i) {
                if (dictdetail::SplitUtf16Codepoints(
                        gsl::at(results, i)).size() >= 2) {
                    phrase_slots.push_back(i);
                    phrases.push_back(gsl::at(results, i));
                }
            }
            if (phrases.size() > 1) {
                std::vector<std::wstring> ordered;
                ordered.reserve(phrases.size());
                for (const auto& favorite : promoted->second) {
                    if (std::find(
                            phrases.begin(), phrases.end(), favorite) !=
                        phrases.end()) {
                        ordered.push_back(favorite);
                    }
                }
                for (auto& phrase : phrases) {
                    if (std::find(
                            ordered.begin(), ordered.end(), phrase) ==
                        ordered.end()) {
                        ordered.push_back(std::move(phrase));
                    }
                }
                for (size_t i = 0; i < phrase_slots.size(); ++i) {
                    gsl::at(results, gsl::at(phrase_slots, i)) =
                        std::move(gsl::at(ordered, i));
                }
            }
        }
    }
    return results;
}

CandidateSnapshot CandidateQuery::QueryImpl(
    std::wstring_view code,
    bool include_display_hints,
    bool convert_output,
    CandidateQueryStats* stats) const {
    if (stats) {
        *stats = {};
    }
    const bool has_wildcard =
        code.find(L'z') !=
            std::wstring_view::npos ||
        code.find(L'Z') !=
            std::wstring_view::npos;
    if (stats) {
        stats->kind = Kind(code);
    }
    const uint32_t exact_code = PackWubiCode(code);
    if (exact_code == 0) {
        CandidateSnapshot empty;
        if (stats) {
            empty.stats = *stats;
        }
        return empty;
    }
    Expects(!options_.full_code_practice || options_.full_code_index);

    constexpr size_t kMaxCandidateResults = 50;
    CandidateSnapshot snapshot;
    auto& results = snapshot.submitted_candidates;
    const auto& state = dictionary_.State();
    if (has_wildcard) {
        if (options_.full_code_practice) {
            if (stats) {
                snapshot.stats =
                    *stats;
            }
            return snapshot;
        }
        const auto append_wildcard_word =
            [&](uint32_t packed_code, std::wstring_view word) {
                if (stats) {
                    ++stats
                        ->scanned_entries;
                }
                if (!dictdetail::AllowsCandidateWord(
                        word, options_.single_character_mode)) {
                    return false;
                }
                const size_t previous_size = results.size();
                AppendUniqueWord(results, word);
                if (include_display_hints && results.size() > previous_size) {
                    snapshot.display_candidates.push_back(
                        std::wstring(word) + L"(" +
                        UnpackWubiCode(packed_code) + L")");
                }
                return results.size() >= kMaxCandidateResults;
            };
        for (const auto& mapped : state.ActiveDictionaries()) {
            if (stats) {
                ++stats
                    ->mapped_dictionary_hits;
            }
            mapped->LookupWildcard(
                code,
                results,
                kMaxCandidateResults,
                include_display_hints
                    ? &snapshot.display_candidates
                    : nullptr,
                options_.single_character_mode,
                stats
                    ? &stats
                          ->scanned_entries
                    : nullptr);
            if (results.size() >= kMaxCandidateResults) {
                break;
            }
        }
        if (results.size() < kMaxCandidateResults) {
            for (const auto& [packed, words] : state.UserEntries()) {
                if (!MatchesWildcardPattern(packed, code)) {
                    continue;
                }
                for (const auto& word : words) {
                    if (stats) {
                        ++stats
                            ->scanned_entries;
                    }
                    if (append_wildcard_word(packed, word)) {
                        break;
                    }
                }
                if (results.size() >= kMaxCandidateResults) {
                    break;
                }
            }
        }
        if (results.size() < kMaxCandidateResults) {
            for (const auto& entry : kSortedBuiltinWubi86Dict) {
                if (stats) {
                    ++stats
                        ->scanned_entries;
                }
                if (MatchesWildcardPattern(entry.packed_code, code) &&
                    append_wildcard_word(
                        entry.packed_code, entry.word)) {
                    break;
                }
            }
        }
    } else {
        results = LookupExact(
            exact_code,
            options_.full_code_practice
                ? options_.full_code_index
                : nullptr,
            stats);
        if (results.size() > kMaxCandidateResults) {
            results.resize(kMaxCandidateResults);
        }
        if (include_display_hints) {
            snapshot.display_candidates = results;
        }
        if (!options_.full_code_practice &&
            options_.enable_code_completion &&
            results.size() < kMaxCandidateResults) {
            const uint32_t prefix_hi = PackWubiPrefixUpperBound(code);
            const auto append_prefix_word =
                [&](uint32_t packed_code, std::wstring_view word) {
                    if (stats) {
                        ++stats
                            ->scanned_entries;
                    }
                    if (!dictdetail::AllowsCandidateWord(
                            word, options_.single_character_mode)) {
                        return false;
                    }
                    const size_t previous_size = results.size();
                    AppendUniqueWord(results, word);
                    if (include_display_hints &&
                        results.size() > previous_size) {
                        const std::wstring code_text =
                            UnpackWubiCode(packed_code);
                        const std::wstring_view suffix =
                            code_text.size() > code.size()
                                ? std::wstring_view(code_text).substr(code.size())
                                : std::wstring_view(code_text);
                        snapshot.display_candidates.push_back(
                            std::wstring(word) + L"(~" +
                            std::wstring(suffix) + L")");
                    }
                    return results.size() >= kMaxCandidateResults;
                };
            for (const auto& mapped : state.ActiveDictionaries()) {
                if (stats) {
                    ++stats
                        ->mapped_dictionary_hits;
                }
                mapped->LookupPrefix(
                    exact_code,
                    exact_code,
                    prefix_hi,
                    results,
                    kMaxCandidateResults,
                    code,
                    include_display_hints
                        ? &snapshot.display_candidates
                        : nullptr,
                    options_.single_character_mode,
                    stats
                        ? &stats
                              ->scanned_entries
                        : nullptr);
                if (results.size() >= kMaxCandidateResults) {
                    break;
                }
            }
            if (results.size() < kMaxCandidateResults) {
                for (auto it = state.UserEntries().upper_bound(exact_code);
                    it != state.UserEntries().end() &&
                    it->first <= prefix_hi;
                    ++it) {
                    for (const auto& word : it->second) {
                        if (stats) {
                            ++stats
                                ->scanned_entries;
                        }
                        if (!state.IsEntryRemoved(it->first, word) &&
                            append_prefix_word(it->first, word)) {
                            break;
                        }
                    }
                    if (results.size() >= kMaxCandidateResults) {
                        break;
                    }
                }
            }
            if (results.size() < kMaxCandidateResults) {
                for (const auto& entry : kSortedBuiltinWubi86Dict) {
                    if (stats) {
                        ++stats
                            ->scanned_entries;
                    }
                    if (entry.packed_code <= exact_code) {
                        continue;
                    }
                    if (entry.packed_code > prefix_hi) {
                        break;
                    }
                    if (!state.IsEntryRemoved(
                            entry.packed_code, entry.word) &&
                        append_prefix_word(
                            entry.packed_code, entry.word)) {
                        break;
                    }
                }
            }
        }
    }

    snapshot.original_candidates = results;
    if (!include_display_hints) {
        snapshot.display_candidates = results;
    }
    if (stats) {
        stats->candidate_count =
            snapshot
                .submitted_candidates
                .size();
        if (stats->candidate_count >=
            kMaxCandidateResults) {
            stats->truncation =
                CandidateTruncationReason::
                    CandidateLimit;
        }
        snapshot.stats = *stats;
    }
    if (convert_output) {
        return ConvertSnapshot(std::move(snapshot));
    }
    return snapshot;
}

CandidateSnapshot CandidateQuery::ConvertSnapshot(
    CandidateSnapshot snapshot) const {
    if (options_.output_conversion == OutputConversion::Off) {
        return snapshot;
    }
    Expects(
        snapshot.original_candidates.size() ==
        snapshot.submitted_candidates.size());
    Expects(
        snapshot.display_candidates.size() ==
        snapshot.submitted_candidates.size());
    Expects(options_.conversion_index != nullptr);
    CandidateSnapshot converted;
    converted.stats = snapshot.stats;
    converted.original_candidates.reserve(
        snapshot.original_candidates.size());
    converted.submitted_candidates.reserve(
        snapshot.submitted_candidates.size());
    converted.display_candidates.reserve(
        snapshot.display_candidates.size());
    for (size_t i = 0; i < snapshot.submitted_candidates.size(); ++i) {
        auto& original = gsl::at(snapshot.original_candidates, i);
        auto candidate = ConvertOutput(original);
        if (std::ranges::contains(
                converted.submitted_candidates, candidate)) {
            continue;
        }
        auto display = std::move(
            gsl::at(snapshot.display_candidates, i));
        display.replace(0, original.size(), candidate);
        converted.original_candidates.push_back(std::move(original));
        converted.submitted_candidates.push_back(std::move(candidate));
        converted.display_candidates.push_back(std::move(display));
    }
    converted.stats.candidate_count =
        converted
            .submitted_candidates
            .size();
    return converted;
}

} // namespace qiqi
