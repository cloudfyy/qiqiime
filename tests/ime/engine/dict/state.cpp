// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dict/test.h"

#include "ime/engine/dictstate.h"

namespace qiqi::test::dict_cases {

void TestDictionaryStateSwap() {
    DictionaryState active;
    active.AddEntry(L"abcd", L"old");
    active.PinEntry(L"abcd", L"pinned");
    active.BlockEntry(L"abcd", L"blocked");
    active.PromotedPhrases()[PackWubiCode(L"abcd")].push_back(L"phrase");
    const auto mapped = std::make_shared<WubiMappedDict>();
    active.ActiveDictionaries().push_back(mapped);
    active.PrimaryDictionary() = mapped;

    DictionaryState staged = active;
    staged.ClearUserEntries();
    staged.AddEntry(L"abcd", L"new");
    active.Swap(staged);

    QIQI_TEST_CHECK(active.UserEntries().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"new"});
    QIQI_TEST_CHECK(active.PinnedEntries().empty());
    QIQI_TEST_CHECK(active.BlockedEntries().empty());
    QIQI_TEST_CHECK(active.PromotedPhrases().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"phrase"});
    QIQI_TEST_CHECK(active.ActiveDictionaries().size() == 1 &&
        active.ActiveDictionaries().front() == mapped &&
        active.PrimaryDictionary() == mapped);

    const std::vector<std::wstring> previous_words{L"old", L"pinned"};
    QIQI_TEST_CHECK(staged.UserEntries().at(PackWubiCode(L"abcd")) ==
        previous_words);
    QIQI_TEST_CHECK(staged.PinnedEntries().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"pinned"});
    QIQI_TEST_CHECK(staged.BlockedEntries().at(PackWubiCode(L"abcd")) ==
        std::vector<std::wstring>{L"blocked"});
}

} // namespace qiqi::test::dict_cases
