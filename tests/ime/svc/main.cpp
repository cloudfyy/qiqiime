// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/svc/test.h"

namespace qiqi::test {

void RunTsfServiceTests() {
    using namespace service_cases;
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    RunTsfTestStage("service.shift", TestShiftTapTracking);
    RunTsfTestStage(
        "service.activation-default-mode",
        TestActivationRestoresConfiguredInputMode);
    RunTsfTestStage("service.limitation-notices", TestFunctionalLimitationNotifications);
    RunTsfTestStage("service.dictionary-edit-notices", TestExplicitDictionaryFailureNotifications);
    RunTsfTestStage(
        "service.async-primary-publish",
        TestAsyncPrimaryDictionaryPublishAfterConfigChange);
    RunTsfTestStage("service.key-flow", TestQiQiTextServiceLifecycleAndKeyFlow);
    RunTsfTestStage("service.emoji", TestEmojiSessionRouting);
    RunTsfTestStage("service.focus-performance", TestFocusPerformanceLogs);
    RunTsfTestStage("service.focus-performance-repeat", TestFocusPerformanceLogs);
}

void RunTsfCandidateLayoutTests() {
    service_cases::TestQiQiTextServiceLayoutFlow();
}

} // namespace qiqi::test
