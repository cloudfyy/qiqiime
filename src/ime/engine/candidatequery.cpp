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
namespace {

CandidateSource MappedCandidateSource(
    const DictionaryState& state,
    const std::shared_ptr<const WubiMappedDict>& mapped) noexcept {
    if (mapped == state.PrimaryDictionary()) {
        return CandidateSource::PrimaryDictionary;
    }
    if (mapped == state.ExtraDictionary()) {
        return CandidateSource::ExtraDictionary;
    }
    return CandidateSource::MappedDictionary;
}

std::wstring CandidateWildcardDisplay(
    std::wstring_view word,
    uint32_t packed_code,
    bool include_hint) {
    if (!include_hint) {
        return std::wstring(word);
    }
    return std::wstring(word) +
        L"(" +
        UnpackWubiCode(packed_code) +
        L")";
}

std::wstring CandidateCompletionDisplay(
    std::wstring_view word,
    uint32_t packed_code,
    std::wstring_view typed_prefix,
    bool include_hint) {
    if (!include_hint) {
        return std::wstring(word);
    }
    const std::wstring code =
        UnpackWubiCode(packed_code);
    const std::wstring_view suffix =
        code.size() > typed_prefix.size()
            ? std::wstring_view(code).substr(
                  typed_prefix.size())
            : std::wstring_view(code);
    return std::wstring(word) +
        L"(~" +
        std::wstring(suffix) +
        L")";
}

bool AppendCandidate(
    CandidateSnapshot& snapshot,
    uint32_t packed_code,
    std::wstring_view word,
    std::wstring display,
    CandidateSource source,
    size_t source_index = 0,
    CandidateOrderBasis order_basis =
        CandidateOrderBasis::DictionaryOrder) {
    const auto existing =
        std::ranges::find(
            snapshot.submitted_candidates,
            word);
    if (existing !=
        snapshot.submitted_candidates.end()) {
        const auto index = gsl::narrow_cast<size_t>(
            existing -
            snapshot.submitted_candidates.begin());
        gsl::at(snapshot.candidate_identities, index)
            .AddSource(source, source_index);
        return false;
    }

    CandidateIdentity identity;
    identity.packed_code = packed_code;
    identity.order_basis = order_basis;
    identity.AddSource(source, source_index);
    snapshot.original_candidates.emplace_back(word);
    snapshot.submitted_candidates.emplace_back(word);
    snapshot.display_candidates.push_back(
        std::move(display));
    snapshot.candidate_identities.push_back(identity);
    return true;
}

void ResizeCandidateSnapshot(
    CandidateSnapshot& snapshot,
    size_t size) {
    snapshot.original_candidates.resize(size);
    snapshot.submitted_candidates.resize(size);
    snapshot.display_candidates.resize(size);
    snapshot.candidate_identities.resize(size);
}

void ReorderPromotedPhrases(
    CandidateSnapshot& snapshot,
    const std::vector<std::wstring>& promoted,
    size_t pinned_count) {
    struct CandidateRow {
        std::wstring original;
        std::wstring submitted;
        std::wstring display;
        CandidateIdentity identity;
    };

    std::vector<size_t> phrase_slots;
    for (size_t index = pinned_count;
         index < snapshot.submitted_candidates.size();
         ++index) {
        if (dictdetail::SplitUtf16Codepoints(
                gsl::at(
                    snapshot.submitted_candidates,
                    index))
                .size() >= 2) {
            phrase_slots.push_back(index);
        }
    }
    if (phrase_slots.size() < 2) {
        return;
    }

    std::vector<size_t> ordered_sources;
    ordered_sources.reserve(phrase_slots.size());
    for (const auto& favorite : promoted) {
        const auto found = std::ranges::find_if(
            phrase_slots,
            [&](size_t index) {
                return gsl::at(
                           snapshot.submitted_candidates,
                           index) == favorite;
            });
        if (found != phrase_slots.end() &&
            !std::ranges::contains(
                ordered_sources, *found)) {
            ordered_sources.push_back(*found);
        }
    }
    for (const size_t index : phrase_slots) {
        if (!std::ranges::contains(
                ordered_sources, index)) {
            ordered_sources.push_back(index);
        }
    }
    if (ordered_sources == phrase_slots) {
        for (const size_t index : phrase_slots) {
            auto& identity =
                gsl::at(
                    snapshot.candidate_identities,
                    index);
            if (std::ranges::contains(
                    promoted,
                    gsl::at(
                        snapshot.original_candidates,
                        index))) {
                identity.order_basis =
                    CandidateOrderBasis::
                        PromotedPhrase;
            }
        }
        return;
    }

    std::vector<CandidateRow> rows;
    rows.reserve(
        snapshot.submitted_candidates.size());
    for (size_t index = 0;
         index < snapshot.submitted_candidates.size();
         ++index) {
        rows.push_back({
            std::move(
                gsl::at(
                    snapshot.original_candidates,
                    index)),
            std::move(
                gsl::at(
                    snapshot.submitted_candidates,
                    index)),
            std::move(
                gsl::at(
                    snapshot.display_candidates,
                    index)),
            gsl::at(
                snapshot.candidate_identities,
                index),
        });
    }
    std::vector<size_t> source_order(
        rows.size());
    for (size_t index = 0;
         index < source_order.size();
         ++index) {
        gsl::at(source_order, index) = index;
    }
    for (size_t index = 0;
         index < phrase_slots.size();
         ++index) {
        gsl::at(
            source_order,
            gsl::at(phrase_slots, index)) =
            gsl::at(ordered_sources, index);
    }

    snapshot.original_candidates.clear();
    snapshot.submitted_candidates.clear();
    snapshot.display_candidates.clear();
    snapshot.candidate_identities.clear();
    snapshot.original_candidates.reserve(rows.size());
    snapshot.submitted_candidates.reserve(rows.size());
    snapshot.display_candidates.reserve(rows.size());
    snapshot.candidate_identities.reserve(rows.size());
    for (size_t target = 0;
         target < source_order.size();
         ++target) {
        auto& row =
            gsl::at(rows, gsl::at(source_order, target));
        if (std::ranges::contains(
                phrase_slots, target) &&
            std::ranges::contains(
                promoted, row.original)) {
            row.identity.order_basis =
                CandidateOrderBasis::
                    PromotedPhrase;
        }
        snapshot.original_candidates.push_back(
            std::move(row.original));
        snapshot.submitted_candidates.push_back(
            std::move(row.submitted));
        snapshot.display_candidates.push_back(
            std::move(row.display));
        snapshot.candidate_identities.push_back(
            row.identity);
    }
}

} // namespace

CandidateQuery::CandidateQuery(
    const DictionaryRuntime& dictionary,
    CandidateQueryOptions options) noexcept
    : dictionary_(dictionary), options_(options) {
    Expects(
        options_.character_set_filter ==
            CharacterSetFilter::AllUnicode ||
        options_.character_set_index !=
            nullptr);
    Expects(
        !options_.show_pinyin_hint ||
        options_.pinyin_index != nullptr);
}

bool CandidateQuery::AllowsWord(
    std::wstring_view word)
    const noexcept {
    return dictdetail::AllowsCandidateWord(
        word,
        options_.single_character_mode,
        options_.character_set_filter,
        options_.character_set_index);
}

bool CandidateQuery::AllowsExactWord(
    uint32_t packed_code,
    std::wstring_view word,
    const FullCodeIndex* full_codes) const {
    return dictdetail::AllowsExactCandidate(
        packed_code,
        word,
        options_.single_character_mode,
        full_codes,
        options_.character_set_filter,
        options_.character_set_index);
}

CandidateQueryBudget::CandidateQueryBudget(
    CandidateQueryBudgetSettings settings,
    CandidateQueryStats& stats) noexcept
    : settings_(settings),
      stats_(stats),
      started_ns_(
          settings_.max_duration_ns !=
                      0 &&
                  settings_.clock
              ? settings_.clock()
              : 0) {
    settings_.time_check_interval =
        std::max<uint64_t>(
            1,
            settings_.time_check_interval);
}

bool CandidateQueryBudget::Checkpoint() noexcept {
    if (stopped_) {
        return false;
    }
    const bool check_time =
        checkpoint_count_++
            % settings_.time_check_interval ==
        0;
    return !check_time ||
        !TimeExpired();
}

bool CandidateQueryBudget::AllowScan() noexcept {
    if (!Checkpoint()) {
        return false;
    }
    if (settings_.max_scanned_entries != 0 &&
        stats_.scanned_entries >=
            settings_.max_scanned_entries) {
        Mark(
            CandidateTruncationReason::
                ScanBudget);
        return false;
    }
    ++stats_.scanned_entries;
    return true;
}

void CandidateQueryBudget::MarkCandidateLimit()
    noexcept {
    if (stats_.truncation ==
        CandidateTruncationReason::None) {
        stats_.truncation =
            CandidateTruncationReason::
                CandidateLimit;
    }
}

bool CandidateQueryBudget::TimeExpired() noexcept {
    if (settings_.max_duration_ns == 0 ||
        !settings_.clock) {
        return false;
    }
    const uint64_t now =
        settings_.clock();
    if (now < started_ns_) {
        return false;
    }
    if (now - started_ns_ <
        settings_.max_duration_ns) {
        return false;
    }
    Mark(
        CandidateTruncationReason::
            TimeBudget);
    return true;
}

void CandidateQueryBudget::Mark(
    CandidateTruncationReason reason)
    noexcept {
    if (stats_.truncation ==
        CandidateTruncationReason::None) {
        stats_.truncation = reason;
    }
    stopped_ = true;
}

CandidateQueryKind
CandidateQuery::Kind(
    std::wstring_view code)
    const noexcept {
    if (options_.single_character_mode ||
        options_.full_code_practice ||
        options_.character_set_filter !=
            CharacterSetFilter::AllUnicode) {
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
    CandidateQueryStats local;
    local.kind =
        CandidateQueryKind::
            ReverseLookup;
    CandidateQueryBudget budget(
        options_.budget, local);
    CandidateSnapshot snapshot;
    const auto candidates =
        index.LookupWithBudget(
            syllable,
            budget,
            0);
    snapshot.original_candidates.reserve(
        std::min(
            candidates.size(),
            kMaxCandidateResults));
    snapshot.submitted_candidates.reserve(
        std::min(
            candidates.size(),
            kMaxCandidateResults));
    snapshot.display_candidates.reserve(
        std::min(
            candidates.size(),
            kMaxCandidateResults));
    snapshot.candidate_identities.reserve(
        std::min(
            candidates.size(),
            kMaxCandidateResults));
    for (size_t candidate_index = 0;
         candidate_index < candidates.size();
         ++candidate_index) {
        const auto& candidate =
            gsl::at(
                candidates,
                candidate_index);
        if (!AllowsWord(candidate)) {
            continue;
        }
        if (snapshot.submitted_candidates.size() >=
            kMaxCandidateResults) {
            budget.MarkCandidateLimit();
            break;
        }
        const auto code = dictionary_.LookupCharacterCode(candidate);
        CandidateIdentity identity;
        identity.packed_code = PackWubiCode(code);
        identity.order_basis =
            CandidateOrderBasis::ReverseLookup;
        identity.AddSource(
            CandidateSource::Pinyin);
        snapshot.original_candidates.push_back(
            candidate);
        snapshot.submitted_candidates.push_back(
            candidate);
        snapshot.display_candidates.push_back(
            candidate +
            L"(" +
            (code.empty() ? L"-" : code) +
            L")");
        snapshot.candidate_identities.push_back(
            identity);
    }
    if (options_.show_pinyin_hint) {
        Expects(
            options_.pinyin_index !=
            nullptr);
        snapshot =
            AnnotatePinyinSnapshot(
                std::move(snapshot),
                index);
    }
    local.candidate_count =
        snapshot
            .submitted_candidates
            .size();
    snapshot.stats = local;
    if (stats) {
        *stats = local;
    }
    return snapshot;
}

std::vector<std::wstring> CandidateQuery::LookupExact(std::wstring_view code) const {
    CandidateQueryStats stats;
    stats.kind = CandidateQueryKind::Exact;
    CandidateQueryBudget budget(
        {
            .max_scanned_entries = 0,
            .max_duration_ns = 0,
            .time_check_interval = 1,
            .clock = nullptr,
        },
        stats);
    auto snapshot = LookupExactSnapshot(
        PackWubiCode(code), nullptr, budget);
    stats.candidate_count =
        snapshot.submitted_candidates.size();
    return std::move(snapshot.submitted_candidates);
}

std::vector<std::wstring> CandidateQuery::LookupInputExact(
    uint32_t packed_code,
    CandidateQueryStats* stats) const {
    Expects(!options_.full_code_practice || options_.full_code_index);
    CandidateQueryStats local;
    local.kind = CandidateQueryKind::Exact;
    CandidateQueryBudget budget(
        options_.budget, local);
    auto snapshot = LookupExactSnapshot(
        packed_code,
        options_.full_code_practice
            ? options_.full_code_index
            : nullptr,
        budget);
    local.candidate_count =
        snapshot.submitted_candidates.size();
    if (stats) {
        *stats = local;
    }
    return std::move(snapshot.submitted_candidates);
}

std::wstring CandidateQuery::ConvertOutput(std::wstring_view text) const {
    if (options_.output_conversion == OutputConversion::Off) {
        return std::wstring(text);
    }
    Expects(options_.conversion_index != nullptr);
    return options_.conversion_index->Convert(text, options_.output_conversion);
}

CandidateSnapshot CandidateQuery::LookupExactSnapshot(
    uint32_t packed_code,
    const FullCodeIndex* full_codes,
    CandidateQueryBudget& budget) const {
    if (packed_code == 0) {
        return {};
    }

    CandidateSnapshot snapshot;
    const auto& state = dictionary_.State();
    const auto append_exact_word = [&](
        std::wstring_view word,
        CandidateSource source,
        size_t source_index = 0,
        CandidateOrderBasis order_basis =
            CandidateOrderBasis::DictionaryOrder) {
        if (AllowsExactWord(
                packed_code,
                word,
                full_codes) &&
            !state.IsEntryRemoved(packed_code, word)) {
            AppendCandidate(
                snapshot,
                packed_code,
                word,
                std::wstring(word),
                source,
                source_index,
                order_basis);
        }
    };
    if (const auto pin_it = state.PinnedEntries().find(packed_code);
        pin_it != state.PinnedEntries().end()) {
        for (const auto& word : pin_it->second) {
            if (!budget.AllowScan()) {
                break;
            }
            append_exact_word(
                word,
                CandidateSource::Pinned,
                0,
                CandidateOrderBasis::Pinned);
        }
    }
    const size_t pinned_count =
        snapshot.submitted_candidates.size();

    for (size_t index = 0;
         budget.Complete() &&
         index < state.ActiveDictionaries().size();
         ++index) {
        const auto& mapped =
            gsl::at(state.ActiveDictionaries(), index);
        ++budget.Stats().mapped_dictionary_hits;
        mapped->VisitExact(
            packed_code,
            [&]() {
                return budget.AllowScan();
            },
            [&](uint32_t, std::wstring_view word) {
                if (AllowsExactWord(
                        packed_code,
                        word,
                        full_codes) &&
                    !state.IsEntryRemoved(
                        packed_code, word)) {
                    AppendCandidate(
                        snapshot,
                        packed_code,
                        word,
                        std::wstring(word),
                        MappedCandidateSource(
                            state, mapped),
                        index);
                }
                return true;
            });
    }
    if (budget.Complete()) {
        const auto it =
            state.UserEntries().find(packed_code);
        if (it != state.UserEntries().end()) {
            for (const auto& word :
                 it->second) {
                if (!budget.AllowScan()) {
                    break;
                }
                append_exact_word(
                    word,
                    CandidateSource::
                        UserDictionary);
            }
        }
    }
    for (const auto& entry :
         kSortedBuiltinWubi86Dict) {
        if (!budget.Complete()) {
            break;
        }
        if (!budget.AllowScan()) {
            break;
        }
        if (entry.packed_code == packed_code) {
            append_exact_word(
                entry.word,
                CandidateSource::
                    BuiltinDictionary);
        } else if (entry.packed_code > packed_code) {
            break;
        }
    }

    if (budget.Complete() &&
        !options_.single_character_mode &&
        dictionary_.DynamicPhraseFreq() &&
        snapshot.submitted_candidates.size() >
            pinned_count + 1) {
        if (const auto promoted = state.PromotedPhrases().find(packed_code);
            promoted != state.PromotedPhrases().end()) {
            ReorderPromotedPhrases(
                snapshot,
                promoted->second,
                pinned_count);
        }
    }
    return snapshot;
}

CandidateSnapshot CandidateQuery::QueryImpl(
    std::wstring_view code,
    bool include_display_hints,
    bool convert_output,
    CandidateQueryStats* stats) const {
    CandidateQueryStats local;
    local.kind = Kind(code);
    CandidateQueryBudget budget(
        options_.budget, local);
    const bool has_wildcard =
        code.find(L'z') !=
            std::wstring_view::npos ||
        code.find(L'Z') !=
            std::wstring_view::npos;
    const uint32_t exact_code = PackWubiCode(code);
    const auto finish =
        [&](CandidateSnapshot result) {
            result.stats = local;
            if (convert_output &&
                budget.Complete()) {
                result =
                    ConvertSnapshot(
                        std::move(result),
                        budget);
            }
            if (options_.show_pinyin_hint) {
                result =
                    AnnotatePinyinSnapshot(
                        std::move(result),
                        *options_
                             .pinyin_index);
            }
            result.stats = local;
            result.stats.candidate_count =
                result.submitted_candidates.size();
            if (stats) {
                *stats = result.stats;
            }
            return result;
        };
    if (exact_code == 0) {
        return finish({});
    }
    Expects(!options_.full_code_practice || options_.full_code_index);

    CandidateSnapshot snapshot;
    const auto& state = dictionary_.State();
    if (has_wildcard) {
        if (options_.full_code_practice) {
            return finish(
                std::move(snapshot));
        }
        const auto append_wildcard_word = [&](
            uint32_t packed_code,
            std::wstring_view word,
            CandidateSource source,
            size_t source_index = 0) {
            if (!budget.AllowScan()) {
                return false;
            }
            if (!AllowsWord(word)) {
                return true;
            }
            const std::wstring display =
                CandidateWildcardDisplay(
                    word,
                    packed_code,
                    include_display_hints);
            AppendCandidate(
                snapshot,
                packed_code,
                word,
                display,
                source,
                source_index);
            if (snapshot.submitted_candidates.size() <
                kMaxCandidateResults) {
                return true;
            }
            budget.MarkCandidateLimit();
            return false;
        };
        for (size_t index = 0;
             budget.Complete() &&
             index < state.ActiveDictionaries().size();
             ++index) {
            const auto& mapped =
                gsl::at(state.ActiveDictionaries(), index);
            ++local.mapped_dictionary_hits;
            mapped->VisitWildcard(
                code,
                [&]() {
                    return budget.AllowScan();
                },
                [&](uint32_t packed_code, std::wstring_view word) {
                    if (!AllowsWord(word)) {
                        return true;
                    }
                    const std::wstring display =
                        CandidateWildcardDisplay(
                            word,
                            packed_code,
                            include_display_hints);
                    AppendCandidate(
                        snapshot,
                        packed_code,
                        word,
                        display,
                        MappedCandidateSource(state, mapped),
                        index);
                    if (snapshot.submitted_candidates.size() >=
                        kMaxCandidateResults) {
                        budget.MarkCandidateLimit();
                        return false;
                    }
                    return budget.Complete();
                });
            if (snapshot.submitted_candidates.size() >=
                kMaxCandidateResults) {
                budget.MarkCandidateLimit();
                break;
            }
        }
        if (snapshot.submitted_candidates.size() <
            kMaxCandidateResults) {
            for (const auto& [packed, words] :
                 state.UserEntries()) {
                if (!budget.AllowScan()) {
                    break;
                }
                if (!MatchesWildcardPattern(packed, code)) {
                    continue;
                }
                for (const auto& word : words) {
                    if (!append_wildcard_word(
                            packed,
                            word,
                            CandidateSource::
                                UserDictionary)) {
                        break;
                    }
                }
                if (snapshot.submitted_candidates.size() >=
                    kMaxCandidateResults) {
                    budget.MarkCandidateLimit();
                    break;
                }
            }
        }
        if (snapshot.submitted_candidates.size() <
            kMaxCandidateResults) {
            for (const auto& entry : kSortedBuiltinWubi86Dict) {
                if (!budget.AllowScan()) {
                    break;
                }
                if (MatchesWildcardPattern(
                        entry.packed_code, code) &&
                    AllowsWord(entry.word)) {
                    AppendCandidate(
                        snapshot,
                        entry.packed_code,
                        entry.word,
                        CandidateWildcardDisplay(
                            entry.word,
                            entry.packed_code,
                            include_display_hints),
                        CandidateSource::BuiltinDictionary);
                    if (snapshot.submitted_candidates.size() >=
                        kMaxCandidateResults) {
                        budget.MarkCandidateLimit();
                        break;
                    }
                }
            }
        }
    } else {
        snapshot = LookupExactSnapshot(
            exact_code,
            options_.full_code_practice
                ? options_.full_code_index
                : nullptr,
            budget);
        if (snapshot.submitted_candidates.size() >
            kMaxCandidateResults) {
            ResizeCandidateSnapshot(
                snapshot, kMaxCandidateResults);
            budget.MarkCandidateLimit();
        }
        if (!options_.full_code_practice &&
            options_.enable_code_completion &&
            budget.Complete() &&
            snapshot.submitted_candidates.size() <
                kMaxCandidateResults) {
            const uint32_t prefix_hi = PackWubiPrefixUpperBound(code);
            const auto append_prefix_word = [&](
                uint32_t packed_code,
                std::wstring_view word,
                CandidateSource source,
                size_t source_index = 0,
                bool removed = false) {
                if (!budget.AllowScan()) {
                    return false;
                }
                if (removed ||
                    !AllowsWord(word)) {
                    return true;
                }
                const std::wstring display =
                    CandidateCompletionDisplay(
                        word,
                        packed_code,
                        code,
                        include_display_hints);
                AppendCandidate(
                    snapshot,
                    packed_code,
                    word,
                    display,
                    source,
                    source_index);
                if (snapshot.submitted_candidates.size() <
                    kMaxCandidateResults) {
                    return true;
                }
                budget.MarkCandidateLimit();
                return false;
            };
            for (size_t index = 0;
                 budget.Complete() &&
                 index < state.ActiveDictionaries().size();
                 ++index) {
                const auto& mapped =
                    gsl::at(state.ActiveDictionaries(), index);
                ++local.mapped_dictionary_hits;
                mapped->VisitPrefix(
                    exact_code,
                    exact_code,
                    prefix_hi,
                    [&]() {
                        return budget.AllowScan();
                    },
                    [&](uint32_t packed_code, std::wstring_view word) {
                        if (!AllowsWord(word)) {
                            return true;
                        }
                        AppendCandidate(
                            snapshot,
                            packed_code,
                            word,
                            CandidateCompletionDisplay(
                                word,
                                packed_code,
                                code,
                                include_display_hints),
                            MappedCandidateSource(state, mapped),
                            index);
                        if (snapshot.submitted_candidates.size() >=
                            kMaxCandidateResults) {
                            budget.MarkCandidateLimit();
                            return false;
                        }
                        return budget.Complete();
                    });
                if (snapshot.submitted_candidates.size() >=
                    kMaxCandidateResults) {
                    budget.MarkCandidateLimit();
                    break;
                }
            }
            if (snapshot.submitted_candidates.size() <
                kMaxCandidateResults) {
                for (auto it = state.UserEntries().upper_bound(exact_code);
                    it != state.UserEntries().end() &&
                    it->first <= prefix_hi &&
                    budget.Complete();
                    ++it) {
                    if (!budget.AllowScan()) {
                        break;
                    }
                    for (const auto& word : it->second) {
                        if (!append_prefix_word(
                                it->first,
                                word,
                                CandidateSource::UserDictionary,
                                0,
                                state.IsEntryRemoved(
                                    it->first, word))) {
                            break;
                        }
                    }
                    if (snapshot.submitted_candidates.size() >=
                        kMaxCandidateResults) {
                        budget.MarkCandidateLimit();
                        break;
                    }
                }
            }
            if (snapshot.submitted_candidates.size() <
                kMaxCandidateResults) {
                for (const auto& entry : kSortedBuiltinWubi86Dict) {
                    if (!budget.AllowScan()) {
                        break;
                    }
                    if (entry.packed_code <= exact_code) {
                        continue;
                    }
                    if (entry.packed_code > prefix_hi) {
                        break;
                    }
                    if (state.IsEntryRemoved(
                            entry.packed_code, entry.word) ||
                        !AllowsWord(entry.word)) {
                        continue;
                    }
                    AppendCandidate(
                        snapshot,
                        entry.packed_code,
                        entry.word,
                        CandidateCompletionDisplay(
                            entry.word,
                            entry.packed_code,
                            code,
                            include_display_hints),
                        CandidateSource::BuiltinDictionary);
                    if (snapshot.submitted_candidates.size() >=
                        kMaxCandidateResults) {
                        budget.MarkCandidateLimit();
                        break;
                    }
                }
            }
        }
    }
    return finish(
        std::move(snapshot));
}

CandidateSnapshot CandidateQuery::ConvertSnapshot(
    CandidateSnapshot snapshot,
    CandidateQueryBudget& budget) const {
    if (options_.output_conversion == OutputConversion::Off) {
        return snapshot;
    }
    Expects(
        snapshot.original_candidates.size() ==
        snapshot.submitted_candidates.size());
    Expects(
        snapshot.display_candidates.size() ==
        snapshot.submitted_candidates.size());
    Expects(
        snapshot.candidate_identities.size() ==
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
    converted.candidate_identities.reserve(
        snapshot.candidate_identities.size());
    for (size_t i = 0; i < snapshot.submitted_candidates.size(); ++i) {
        if (!budget.AllowScan()) {
            break;
        }
        auto& original = gsl::at(snapshot.original_candidates, i);
        auto candidate = ConvertOutput(original);
        const auto existing = std::ranges::find(
            converted.submitted_candidates, candidate);
        const auto& identity =
            gsl::at(snapshot.candidate_identities, i);
        if (existing != converted.submitted_candidates.end()) {
            const auto index = gsl::narrow_cast<size_t>(
                existing -
                converted.submitted_candidates.begin());
            gsl::at(converted.candidate_identities, index).sources |=
                identity.sources;
            continue;
        }
        auto display = std::move(
            gsl::at(snapshot.display_candidates, i));
        display.replace(0, original.size(), candidate);
        converted.original_candidates.push_back(std::move(original));
        converted.submitted_candidates.push_back(std::move(candidate));
        converted.display_candidates.push_back(std::move(display));
        converted.candidate_identities.push_back(identity);
    }
    converted.stats = budget.Stats();
    converted.stats.candidate_count =
        converted
            .submitted_candidates
            .size();
    return converted;
}

CandidateSnapshot CandidateQuery::AnnotatePinyinSnapshot(
    CandidateSnapshot snapshot,
    const PinyinIndex& pinyin_index) const {
    Expects(
        snapshot.submitted_candidates.size() ==
        snapshot.display_candidates.size());
    for (size_t index = 0;
         index < snapshot.submitted_candidates.size();
         ++index) {
        const auto& candidate =
            gsl::at(
                snapshot.submitted_candidates,
                index);
        if (!dictdetail::IsSingleUtf16Codepoint(
                candidate)) {
            continue;
        }
        const auto readings =
            pinyin_index.Readings(
                candidate);
        if (readings.empty()) {
            continue;
        }
        auto& display =
            gsl::at(
                snapshot.display_candidates,
                index);
        display.push_back(
            kPinyinAnnotationOpen);
        for (size_t reading_index = 0;
             reading_index < readings.size();
             ++reading_index) {
            if (reading_index != 0) {
                display +=
                    kPinyinAnnotationSeparator;
            }
            display += gsl::at(
                readings, reading_index);
        }
        display.push_back(
            kPinyinAnnotationClose);
    }
    return snapshot;
}

} // namespace qiqi
