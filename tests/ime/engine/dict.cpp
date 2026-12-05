// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dict/test.h"

namespace qiqi::test {

void RunEngineDictTests() {
    using namespace dict_cases;
    TestDictionaryStateSwap();
    TestDictionaryRuntimeStore();
    TestCandidateQuerySnapshot();
    TestPhraseFrequencySaveFailures();
    TestSyncFailureAtomicity();
    TestBinaryDictBufferValidation();
    TestAddEntryAndLookupEdgeCases();
    TestCodeCompletionLookup();
    TestSingleCharacterLookupBeforeCandidateLimit();
    TestFullCodePracticeLookupBeforeCandidateLimit();
    TestFullCodeIndexReadFailure();
    TestCharacterSetLookup();
    TestExternalDictFile();
    TestFallbackCacheSourceIsolation();
    TestCrossProcessDictAndPhraseFreqSync();
    TestCustomPrimaryDictionaryAndFallback();
}

} // namespace qiqi::test
