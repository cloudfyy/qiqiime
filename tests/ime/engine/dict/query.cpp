// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dict/test.h"

#include "ime/engine/candidatequery.h"
#include "ime/engine/conversion.h"
#include "ime/engine/dictruntime.h"
#include "ime/engine/fullcode.h"
#include "ime/engine/pinyin.h"

namespace qiqi::test::dict_cases {

void TestCandidateQuerySnapshot() {
    DictionaryRuntime runtime;
    runtime.AddEntry(L"xxyq", L"头发");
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

    const auto converted = query.Query(L"xxyq", true);
    QIQI_TEST_CHECK(
        converted.original_candidates ==
            std::vector<std::wstring>{L"头发"} &&
        converted.submitted_candidates ==
            std::vector<std::wstring>{L"頭髮"} &&
        converted.display_candidates ==
            std::vector<std::wstring>{L"頭髮"});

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
        completed.original_candidates.size() ==
            completed.submitted_candidates.size() &&
        completed.display_candidates.size() ==
            completed.submitted_candidates.size());

    PinyinIndex pinyin;
    QIQI_TEST_CHECK(pinyin.OpenBundled() == S_OK);
    const auto phonetic = query.QueryPinyin(L"ni", pinyin);
    QIQI_TEST_CHECK(!phonetic.submitted_candidates.empty());
    QIQI_TEST_CHECK(
        phonetic.original_candidates.size() ==
            phonetic.submitted_candidates.size() &&
        phonetic.display_candidates.size() ==
            phonetic.submitted_candidates.size());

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
}

} // namespace qiqi::test::dict_cases
