// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dict/test.h"

#include "ime/engine/candidatequery.h"
#include "ime/engine/conversion.h"
#include "ime/engine/dictruntime.h"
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
}

} // namespace qiqi::test::dict_cases
