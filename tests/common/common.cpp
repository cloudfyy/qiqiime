// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/core/test.h"

namespace qiqi::test {

void RunCommonTests() {
    using namespace common_cases;
    RunCommonTestStage("etw-write", TestEtwWriteDiagnostics);
    RunCommonTestStage("etw-registration", TestEtwRegistrationLifetime);
    RunCommonTestStage("etw-logger", TestEtwLogger);
    RunCommonTestStage("files", TestFileUtilityBoundaries);
    RunCommonTestStage("zip", TestZipArchives);
    RunCommonTestStage("version", TestVersionMechanism);
    RunCommonTestStage("config-equality", TestConfigEqualityCompleteness);
    RunCommonTestStage("config-projections", TestConfigFieldProjections);
    RunCommonTestStage("config-json", TestConfigJson);
    RunCommonTestStage("config-transport", TestConfigTransport);
    RunCommonTestStage("data-transport", TestDataTransport);
    RunCommonTestStage("data-boundaries", TestDataTransportBoundaries);
    RunCommonTestStage("dictionary-plans", TestDictionaryLoadPlans);
    RunCommonTestStage("ini", TestIniConfiguration);
    RunCommonTestStage("scoped-handle", TestScopedHandleTemplate);
    RunCommonTestStage("sound", TestStaticSoundWavs);
    RunCommonTestStage("i18n", TestI18nLocalization);
    RunCommonTestStage("tool-operation", TestToolOperationState);
}

} // namespace qiqi::test
