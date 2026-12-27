// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

namespace qiqi::test {

void TestCompileTimeFsmTransitions();
void TestInputSessionState();
void TestResetKeyPrediction();
void TestRuntimeFsmOutcomes();
void TestRuntimeFsmCompletion();
void TestCandidateCommit();
void TestFirstLevelShortCodes();
void TestFourCodeUniqueAutoCommit();
void TestFifthKeyPushAutoCommit();
void TestCodeCompletionInput();
void TestSingleCharacterInput();
void TestFullCodePracticeInput();
void TestPhraseCharacterSelection();
void TestZPinyinLookup();
void TestWubiDecompositionIndex();
void TestEmojiCatalog();
void TestOutputConversion();
void TestWildcardAndBackspaceAndCancel();
void TestNavigationSelectionAndReturnCommit();

void RunEngineInputTests() {
    TestInputSessionState();
    TestCompileTimeFsmTransitions();
    TestResetKeyPrediction();
    TestRuntimeFsmOutcomes();
    TestRuntimeFsmCompletion();
    TestCandidateCommit();
    TestFirstLevelShortCodes();
    TestFourCodeUniqueAutoCommit();
    TestFifthKeyPushAutoCommit();
    TestCodeCompletionInput();
    TestSingleCharacterInput();
    TestFullCodePracticeInput();
    TestPhraseCharacterSelection();
    TestZPinyinLookup();
    TestWubiDecompositionIndex();
    TestEmojiCatalog();
    TestOutputConversion();
    TestWildcardAndBackspaceAndCancel();
    TestNavigationSelectionAndReturnCommit();
}

} // namespace qiqi::test
