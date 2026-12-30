// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/appearance/skin.h"
#include "common/ui/skinui.h"
#include <optional>

namespace qiqi {
class CandidateUI;
}

namespace qiqi::test {
bool WaitForCandidateWindow(const CandidateUI& ui);
}

namespace qiqi::test::candidate_cases {

void TestCandidateLightDismissEvents();
void TestCandidateTeardownReentry();
void TestCandidateAutomationTeardown();
void TestCandidateStableRepainting();
void TestCandidateFontPreferences();
void TestCandidateUI();
void TestWubiGlyphPreview();
void TestCandidateLayouts(const std::optional<qiqi::ImeSkinSnapshot>& skin_snapshot = std::nullopt);
void TestCandidateHostOwnership();
void TestCandidateInputPaneAvoidance();
void TestCandidateDisplayPreferences(
    const std::optional<qiqi::ImeSkinSnapshot>& skin_snapshot = std::nullopt);
void TestCandidateConstrainedViewport(
    const std::optional<qiqi::ImeSkinSnapshot>& skin_snapshot = std::nullopt);
void TestCandidateSkinRepainting();
void TestCandidateSkinStates();
void TestCandidateAccessibility();
void TestCandidatePagingAccessibility();
void TestCandidatePagingAccessibilityContracts();
void TestCandidateUilessContract();

} // namespace qiqi::test::candidate_cases
