// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dict/test.h"

#include "ime/engine/candidatequery.h"
#include "ime/engine/conversion.h"
#include "ime/engine/dictruntime.h"
#include "ime/engine/fullcode.h"
#include "ime/engine/pinyin.h"

#include <format>
#include <tuple>

namespace qiqi::test::dict_cases {

namespace {
thread_local uint64_t test_query_clock_ns = 0;
thread_local size_t test_query_clock_calls =
    0;
thread_local size_t
    test_query_clock_expire_after =
        1;

uint64_t ExpiredQueryClock() noexcept {
    return test_query_clock_calls++ <
            test_query_clock_expire_after
        ? 0
        : test_query_clock_ns;
}
} // namespace

void TestCandidateQuerySnapshot() {
    DictionaryRuntime runtime;
    DictionaryState::Entries mapped_entries;
    mapped_entries[PackWubiCode(L"xxyq")] = {
        L"头发"};
    std::vector<uint8_t> mapped_buffer;
    WubiMappedDict::CompileEntriesToBinaryBuffer(
        mapped_entries,
        mapped_buffer);
    QIQI_TEST_CHECK(
        runtime.LoadDictionaryFromBinaryBuffer(
            std::move(mapped_buffer)));
    runtime.AddEntry(L"xxyq", L"頭髮");
    runtime.AddEntry(L"xxyu", L"发展");

    ConversionIndex conversion;
    QIQI_TEST_CHECK(conversion.OpenBundled() == S_OK);
    const CandidateQuery query(
        runtime,
        {
            .enable_code_completion = true,
            .output_conversion =
                OutputConversion::SimplifiedToTraditional,
            .conversion_index = &conversion,
        });

    const auto original = query.QueryOriginal(L"xxyq", true);
    QIQI_TEST_CHECK(
        original.original_candidates ==
            (std::vector<std::wstring>{L"头发", L"頭髮"}) &&
        original.submitted_candidates ==
            original.original_candidates &&
        original.display_candidates ==
            original.original_candidates);
    QIQI_TEST_CHECK(
        original.candidate_identities.size() ==
        original.submitted_candidates.size());
    QIQI_TEST_CHECK(
        gsl::at(
            original.candidate_identities,
            0)
                .primary_source ==
            CandidateSource::MappedDictionary &&
        gsl::at(
            original.candidate_identities,
            0)
                .packed_code ==
            PackWubiCode(L"xxyq") &&
        !gsl::at(
             original.candidate_identities,
             0)
             .HasSource(
                 CandidateSource::
                     UserDictionary));
    QIQI_TEST_CHECK(
        gsl::at(
            original.candidate_identities,
            1)
                .primary_source ==
        CandidateSource::UserDictionary);

    const auto converted = query.Query(L"xxyq", true);
    QIQI_TEST_CHECK(
        converted.original_candidates ==
            std::vector<std::wstring>{L"头发"} &&
        converted.submitted_candidates ==
            std::vector<std::wstring>{L"頭髮"} &&
        converted.display_candidates ==
            std::vector<std::wstring>{L"頭髮"});
    QIQI_TEST_CHECK(
        converted.candidate_identities.size() ==
        1);
    QIQI_TEST_CHECK(
        converted.candidate_identities.front()
            .HasSource(
                CandidateSource::
                    MappedDictionary) &&
        converted.candidate_identities.front()
            .HasSource(
                CandidateSource::
                    UserDictionary));

    const auto completed = query.Query(L"xxy", true);
    const auto traditional =
        std::ranges::find(completed.submitted_candidates, L"頭髮");
    QIQI_TEST_CHECK(
        traditional != completed.submitted_candidates.end());
    const size_t traditional_index = gsl::narrow_cast<size_t>(
        traditional - completed.submitted_candidates.begin());
    QIQI_TEST_CHECK(
        traditional_index < completed.original_candidates.size() &&
        traditional_index < completed.display_candidates.size());
    QIQI_TEST_CHECK(
        gsl::at(completed.original_candidates, traditional_index) ==
            L"头发" &&
        gsl::at(completed.display_candidates, traditional_index) ==
            L"頭髮(~q)");
    QIQI_TEST_CHECK(
        gsl::at(
            completed.candidate_identities,
            traditional_index)
                .packed_code ==
        PackWubiCode(L"xxyq"));
    QIQI_TEST_CHECK(
        completed.original_candidates.size() ==
            completed.submitted_candidates.size() &&
        completed.display_candidates.size() ==
            completed.submitted_candidates.size());

    runtime.SetDynamicPhraseFreq(true);
    runtime.PromotePhraseForCode(
        L"xxyq", L"頭髮");
    const auto promoted =
        query.QueryOriginal(L"xxyq", false);
    QIQI_TEST_CHECK(
        promoted.submitted_candidates.front() ==
            L"頭髮" &&
        promoted.candidate_identities.front()
                .order_basis ==
            CandidateOrderBasis::
                PromotedPhrase);

    DictionaryRuntime duplicate_runtime;
    std::vector<uint8_t> duplicate_buffer;
    WubiMappedDict::
        CompileEntriesToBinaryBuffer(
            mapped_entries,
            duplicate_buffer);
    QIQI_TEST_CHECK(
        duplicate_runtime
            .LoadDictionaryFromBinaryBuffer(
                std::move(
                    duplicate_buffer)));
    duplicate_runtime.AddEntry(
        L"xxyq", L"头发");
    const CandidateQuery
        duplicate_query(
            duplicate_runtime);
    const auto duplicate =
        duplicate_query.QueryOriginal(
            L"xxyq");
    QIQI_TEST_CHECK(
        duplicate.submitted_candidates ==
        std::vector<std::wstring>{L"头发"});
    QIQI_TEST_CHECK(
        duplicate.candidate_identities
                .front()
                .primary_source ==
            CandidateSource::MappedDictionary &&
        duplicate.candidate_identities
            .front()
            .HasSource(
                CandidateSource::
                    UserDictionary));

    DictionaryRuntime pinned_runtime;
    pinned_runtime.AddEntry(
        L"xxyq", L"置顶候选");
    pinned_runtime.PinEntry(
        L"xxyq", L"置顶候选");
    const CandidateQuery
        pinned_query(
            pinned_runtime);
    const auto pinned =
        pinned_query.QueryOriginal(
            L"xxyq");
    QIQI_TEST_CHECK(
        pinned.submitted_candidates.front() ==
            L"置顶候选" &&
        pinned.candidate_identities.front()
                .primary_source ==
            CandidateSource::Pinned &&
        pinned.candidate_identities.front()
            .HasSource(
                CandidateSource::
                    UserDictionary) &&
        pinned.candidate_identities.front()
                .order_basis ==
            CandidateOrderBasis::Pinned);

    PinyinIndex pinyin;
    QIQI_TEST_CHECK(pinyin.OpenBundled() == S_OK);
    const auto phonetic = query.QueryPinyin(L"ni", pinyin);
    QIQI_TEST_CHECK(
        pinyin.Lookup(L"ni").size() >
            kMaxCandidateResults &&
        phonetic
                .submitted_candidates
                .size() ==
            kMaxCandidateResults &&
        phonetic.stats.truncation ==
            CandidateTruncationReason::
                CandidateLimit);
    QIQI_TEST_CHECK(
        phonetic.original_candidates.size() ==
            phonetic.submitted_candidates.size() &&
        phonetic.display_candidates.size() ==
            phonetic.submitted_candidates.size());
    QIQI_TEST_CHECK(
        phonetic.candidate_identities.size() ==
        phonetic.submitted_candidates.size());
    QIQI_TEST_CHECK(
        phonetic.candidate_identities.front()
            .primary_source ==
        CandidateSource::Pinyin);
    const CandidateQuery
        bounded_pinyin_query(
            runtime,
            {
                .budget = {
                    .max_scanned_entries =
                        1,
                    .max_duration_ns = 0,
                    .time_check_interval =
                        1,
                },
            });
    CandidateQueryStats
        bounded_pinyin_stats;
    const auto bounded_pinyin =
        bounded_pinyin_query.QueryPinyin(
            L"ni",
            pinyin,
            &bounded_pinyin_stats);
    QIQI_TEST_CHECK(
        bounded_pinyin
            .submitted_candidates
            .empty() &&
        !bounded_pinyin_stats.Complete() &&
        bounded_pinyin_stats.scanned_entries ==
            1 &&
        bounded_pinyin_stats.truncation ==
            CandidateTruncationReason::
                ScanBudget);

    QIQI_TEST_CHECK(
        query.Kind(L"xxyq") ==
            CandidateQueryKind::Exact);
    QIQI_TEST_CHECK(
        query.Kind(L"xxy") ==
            CandidateQueryKind::
                Completion);
    QIQI_TEST_CHECK(
        query.Kind(L"xyzz") ==
            CandidateQueryKind::
                Wildcard);
    CandidateQueryStats completed_stats;
    QIQI_TEST_CHECK(
        !query.Query(
                 L"xxy",
                 false,
                 &completed_stats)
             .submitted_candidates.empty() &&
        completed_stats.kind ==
            query.Kind(L"xxy"));
    const CandidateQuery no_completion(
        runtime,
        {
            .enable_code_completion =
                false,
        });
    QIQI_TEST_CHECK(
        no_completion.Kind(L"xxy") ==
            CandidateQueryKind::Exact);
    const CandidateQuery filtered(
        runtime,
        {
            .single_character_mode =
                true,
        });
    QIQI_TEST_CHECK(
        filtered.Kind(L"xyzz") ==
            CandidateQueryKind::
                MultiFilter);
    QIQI_TEST_CHECK(
        query.QueryPinyin(
                 L"ni",
                 pinyin,
                 &completed_stats)
             .stats.kind ==
            CandidateQueryKind::
                ReverseLookup);

    CandidateQueryStats empty_stats;
    const auto empty =
        query.QueryOriginal(
            L"",
            false,
            &empty_stats);
    QIQI_TEST_CHECK(
        empty.submitted_candidates.empty() &&
        empty.stats.kind ==
            CandidateQueryKind::
                Completion);

    CandidateQueryStats wildcard_stats;
    const auto wildcard =
        query.QueryOriginal(
            L"xxyz",
            false,
            &wildcard_stats);
    QIQI_TEST_CHECK(
        wildcard_stats.kind ==
            CandidateQueryKind::
                Wildcard &&
        wildcard_stats.scanned_entries >
            0 &&
        wildcard_stats.candidate_count ==
            wildcard.submitted_candidates
                .size());
    QIQI_TEST_CHECK(
        wildcard.candidate_identities.size() ==
        wildcard.submitted_candidates.size());
    QIQI_TEST_CHECK(
        wildcard.candidate_identities.empty() ||
        (wildcard.candidate_identities.front()
                 .packed_code != 0 &&
         wildcard.candidate_identities.front()
                 .primary_source !=
             CandidateSource::None));

    FullCodeIndex full_codes;
    QIQI_TEST_CHECK(
        full_codes.OpenBundled() ==
        S_OK);
    const CandidateQuery
        full_code_practice(
            runtime,
            {
                .full_code_practice =
                    true,
                .full_code_index =
                    &full_codes,
            });
    CandidateQueryStats practice_stats;
    const auto practice =
        full_code_practice
            .QueryOriginal(
                L"xxyz",
                false,
                &practice_stats);
    QIQI_TEST_CHECK(
        practice
            .submitted_candidates
            .empty() &&
        practice.stats.kind ==
            CandidateQueryKind::
                MultiFilter);

    DictionaryRuntime complete_empty_runtime;
    complete_empty_runtime.AddEntry(
        L"xxxx", L"只保留词组候选");
    const CandidateQuery
        complete_empty_query(
            complete_empty_runtime,
            {
                .single_character_mode =
                    true,
            });
    CandidateQueryStats
        complete_empty_stats;
    const auto complete_empty =
        complete_empty_query.QueryOriginal(
            L"xxxx",
            false,
            &complete_empty_stats);
    QIQI_TEST_CHECK(
        complete_empty
            .submitted_candidates
            .empty() &&
        complete_empty_stats.Complete() &&
        complete_empty_stats.truncation ==
            CandidateTruncationReason::
                None);

    const CandidateQuery
        scan_limited_query(
            complete_empty_runtime,
            {
                .single_character_mode =
                    true,
                .budget = {
                    .max_scanned_entries =
                        1,
                    .max_duration_ns = 0,
                    .time_check_interval =
                        1,
                },
            });
    CandidateQueryStats scan_stats;
    const auto scan_limited =
        scan_limited_query.QueryOriginal(
            L"xxxx",
            false,
            &scan_stats);
    QIQI_TEST_CHECK(
        scan_limited
            .submitted_candidates
            .empty() &&
        !scan_stats.Complete() &&
        scan_stats.scanned_entries == 1 &&
        scan_stats.truncation ==
            CandidateTruncationReason::
                ScanBudget);

    DictionaryRuntime
        partial_runtime;
    partial_runtime.AddEntry(
        L"abcd", L"甲");
    partial_runtime.AddEntry(
        L"abcd", L"乙");
    const CandidateQuery
        partial_query(
            partial_runtime,
            {
                .budget = {
                    .max_scanned_entries =
                        1,
                    .max_duration_ns = 0,
                    .time_check_interval =
                        1,
                },
            });
    CandidateQueryStats
        partial_stats;
    const auto partial =
        partial_query.QueryOriginal(
            L"abcd",
            false,
            &partial_stats);
    QIQI_TEST_CHECK(
        partial
                .submitted_candidates
                .size() == 1 &&
        partial.original_candidates.size() ==
            1 &&
        partial.display_candidates.size() ==
            1 &&
        partial.candidate_identities
                .size() == 1 &&
        !partial_stats.Complete() &&
        partial_stats.truncation ==
            CandidateTruncationReason::
                ScanBudget);

    const CandidateQuery
        index_limited_query(
            runtime,
            {
                .budget = {
                    .max_scanned_entries =
                        1,
                    .max_duration_ns = 0,
                    .time_check_interval =
                        1,
                },
            });
    CandidateQueryStats
        index_limited_stats;
    const auto index_limited =
        index_limited_query
            .QueryOriginal(
                L"xxyz",
                false,
                &index_limited_stats);
    QIQI_TEST_CHECK(
        index_limited
            .submitted_candidates
            .empty() &&
        index_limited_stats
                .scanned_entries ==
            1 &&
        index_limited_stats.truncation ==
            CandidateTruncationReason::
                ScanBudget);

    test_query_clock_calls = 0;
    test_query_clock_ns = 10;
    const CandidateQuery
        time_limited_query(
            complete_empty_runtime,
            {
                .budget = {
                    .max_scanned_entries =
                        0,
                    .max_duration_ns =
                        10,
                    .time_check_interval =
                        1,
                    .clock =
                        &ExpiredQueryClock,
                },
            });
    CandidateQueryStats time_stats;
    const auto time_limited =
        time_limited_query.QueryOriginal(
            L"xxxx",
            false,
            &time_stats);
    QIQI_TEST_CHECK(
        !time_stats.Complete() &&
        time_stats.truncation ==
            CandidateTruncationReason::
                TimeBudget &&
        time_limited
            .submitted_candidates
            .empty());

    DictionaryRuntime
        conversion_runtime;
    conversion_runtime.AddEntry(
        L"xxxx", L"头发");
    conversion_runtime.AddEntry(
        L"xxxx", L"发展");
    const CandidateQuery
        conversion_baseline(
            conversion_runtime);
    CandidateQueryStats
        conversion_baseline_stats;
    std::ignore =
        conversion_baseline
            .QueryOriginal(
                L"xxxx",
                false,
                &conversion_baseline_stats);
    test_query_clock_calls = 0;
    test_query_clock_ns = 10;
    test_query_clock_expire_after =
        gsl::narrow<size_t>(
            conversion_baseline_stats
                .scanned_entries) +
        2;
    const CandidateQuery
        conversion_budget_query(
            conversion_runtime,
            {
                .output_conversion =
                    OutputConversion::
                        SimplifiedToTraditional,
                .conversion_index =
                    &conversion,
                .budget = {
                    .max_scanned_entries =
                        0,
                    .max_duration_ns =
                        1,
                    .time_check_interval =
                        1,
                    .clock =
                        &ExpiredQueryClock,
                },
            });
    CandidateQueryStats
        conversion_budget_stats;
    const auto
        conversion_budget_snapshot =
            conversion_budget_query
                .Query(
                    L"xxxx",
                    false,
                    &conversion_budget_stats);
    QIQI_TEST_CHECK(
        conversion_budget_snapshot
                .submitted_candidates
                .size() == 1 &&
        conversion_budget_snapshot
                .original_candidates
                .size() == 1 &&
        conversion_budget_snapshot
                .display_candidates
                .size() == 1 &&
        conversion_budget_snapshot
                .candidate_identities
                .size() == 1 &&
        !conversion_budget_stats
             .Complete() &&
        conversion_budget_stats
                .truncation ==
            CandidateTruncationReason::
                TimeBudget);

    DictionaryRuntime limit_runtime;
    for (size_t index = 0;
         index < 51;
         ++index) {
        limit_runtime.AddEntry(
            L"qqqq",
            std::format(
                L"候选{}",
                index));
    }
    const CandidateQuery
        limit_query(limit_runtime);
    CandidateQueryStats limit_stats;
    const auto limited =
        limit_query.QueryOriginal(
            L"qqqq",
            false,
            &limit_stats);
    QIQI_TEST_CHECK(
        limited.submitted_candidates
                .size() == 50 &&
        limited.original_candidates
                .size() == 50 &&
        limited.display_candidates
                .size() == 50 &&
        limited.candidate_identities
                .size() == 50 &&
        !limit_stats.Complete() &&
        limit_stats.truncation ==
            CandidateTruncationReason::
                CandidateLimit);
}

} // namespace qiqi::test::dict_cases
