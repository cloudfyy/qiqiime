// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/support/wubicode.h"
#include "ime/engine/inputsession.h"

#include <windows.h>
#include <string>
#include <utility>
#include <vector>

namespace qiqi::test {

void TestInputSessionState() {
    InputSession session;
    QIQI_TEST_CHECK(session.State() == EngineState::Idle);
    QIQI_TEST_CHECK(session.PageSize() == InputSession::kDefaultPageSize);
    QIQI_TEST_CHECK(session.RawCode().empty());
    QIQI_TEST_CHECK(!session.IsComposing());

    session.SetRawCode(L"abcd");
    session.SetState(EngineState::Composing4);
    session.SetPageSize(2);
    CandidateSnapshot snapshot{
        .original_candidates = {
            L"original1", L"original2", L"original3",
            L"original4", L"original5"},
        .submitted_candidates = {L"one", L"two", L"three", L"four", L"five"},
        .display_candidates = {
            L"one(a)", L"two(b)", L"three(c)",
            L"four(d)", L"five(e)"},
    };
    for (size_t index = 0;
         index < snapshot.submitted_candidates.size();
         ++index) {
        CandidateIdentity identity;
        identity.packed_code =
            PackWubiCode(L"abcd");
        identity.AddSource(
            CandidateSource::UserDictionary);
        snapshot.candidate_identities.push_back(
            identity);
    }
    session.SetCandidates(std::move(snapshot));

    QIQI_TEST_CHECK(session.IsComposing());
    QIQI_TEST_CHECK(session.TotalPages() == 3);
    QIQI_TEST_CHECK(
        session.CurrentPageCandidates() ==
            (std::vector<std::wstring>{L"one", L"two"}));
    QIQI_TEST_CHECK(session.SelectCandidate(4));
    QIQI_TEST_CHECK(
        session.CurrentPage() == 2 &&
        session.SelectedInPage() == 0 &&
        *session.CurrentSelectedCandidate() == L"five");
    QIQI_TEST_CHECK(session.OriginalCandidateAt(4) == L"original5");
    QIQI_TEST_CHECK(
        session.CandidateIdentityAt(4).packed_code ==
        PackWubiCode(L"abcd"));
    session.SelectPreviousCandidate();
    QIQI_TEST_CHECK(
        session.CurrentPage() == 1 &&
        session.SelectedInPage() == 1 &&
        *session.CurrentSelectedCandidate() == L"four");
    session.SelectNextPage();
    QIQI_TEST_CHECK(
        session.CurrentPage() == 2 &&
        session.SelectedInPage() == 0);
    session.SelectPreviousPage();
    QIQI_TEST_CHECK(
        session.CurrentPage() == 1 &&
        session.SelectedInPage() == 0);
    QIQI_TEST_CHECK(session.PageCandidateOffset(1) == 3);

    session.SetCandidateSettings(
        true,
        true,
        OutputConversion::SimplifiedToTraditional,
        CharacterSetFilter::Gbk);
    session.SetFullWidthMode(true);
    session.SetChinesePunctuation(false);
    QIQI_TEST_CHECK(
        session.SingleCharacterMode() &&
        session.FullCodePractice() &&
        session.OutputMode() ==
            OutputConversion::SimplifiedToTraditional &&
        session.CharacterSet() ==
            CharacterSetFilter::Gbk);
    QIQI_TEST_CHECK(
        session.IsFullWidthMode() &&
        !session.IsChinesePunctuation());
    QIQI_TEST_CHECK(
        session.ResolveChinesePunctuation(VK_OEM_7, true) == L"“");
    QIQI_TEST_CHECK(
        session.ResolveChinesePunctuation(VK_OEM_7, true) == L"”");

    const size_t saved_page = session.CurrentPage();
    const size_t saved_selection = session.SelectedInPage();
    auto saved = session.TakeCandidates();
    session.RestoreCandidates(
        std::move(saved), saved_page, saved_selection);
    QIQI_TEST_CHECK(
        session.AllCandidates().size() == 5 &&
        session.AllDisplayCandidates().size() == 5 &&
        session.AllCandidateIdentities().size() == 5);
    QIQI_TEST_CHECK(
        session.CurrentPage() == saved_page &&
        session.SelectedInPage() == saved_selection);
    QIQI_TEST_CHECK(
        session.CandidateIdentityAt(3)
            .HasSource(
                CandidateSource::
                    UserDictionary));

    session.Reset();
    QIQI_TEST_CHECK(
        session.State() == EngineState::Idle &&
        session.RawCode().empty() &&
        session.AllCandidates().empty() &&
        session.CurrentPage() == 0 &&
        session.SelectedInPage() == 0);
    QIQI_TEST_CHECK(
        session.SingleCharacterMode() &&
        session.FullCodePractice() &&
        session.IsFullWidthMode() &&
        !session.IsChinesePunctuation());
    QIQI_TEST_CHECK(session.PageSize() == 2);

    session.SetChineseMode(false);
    QIQI_TEST_CHECK(
        session.State() == EngineState::English &&
        !session.IsChineseMode());
    session.Reset();
    QIQI_TEST_CHECK(session.State() == EngineState::English);
    session.SetChineseMode(true);
    QIQI_TEST_CHECK(
        session.State() == EngineState::Idle &&
        session.IsChineseMode());
}

} // namespace qiqi::test
