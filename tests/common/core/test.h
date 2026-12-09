// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include "common/support/dictcodec.h"
#include "common/support/comobj.h"
#include "common/config/config.h"
#include "common/platform/fileutil.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"
#include "common/log/etwreg.h"
#include "common/log/etwwrite.h"
#include "common/support/RAII.h"
#include "common/clipboard.h"
#include "common/support/sound.h"
#include "common/version.h"
#include "common/ui/uiutil.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <thread>

namespace qiqi::test::common_cases {

void TestEtwWriteDiagnostics();
void TestEtwRegistrationLifetime();
void TestEtwLogger();
void TestFileUtilityBoundaries();
void TestZipArchives();
void TestVersionMechanism();
void TestConfigEqualityCompleteness();
void TestConfigFieldProjections();
void TestConfigJson();
void TestConfigTransport();
void TestDataTransport();
void TestDataTransportBoundaries();
void TestDictionaryLoadPlans();
void TestIniConfiguration();
void TestScopedHandleTemplate();
void TestStaticSoundWavs();
void TestModuleCallbackLifetime();
void TestI18nLocalization();
void TestToolOperationState();

} // namespace qiqi::test::common_cases

namespace qiqi::test {

inline void RunCommonTestStage(
    std::string_view name,
    gsl::not_null<void (*)()> action) {
    std::cerr << "[COMMON-STAGE-BEGIN] " << name << std::endl;
    (*action)();
    std::cerr << "[COMMON-STAGE-END] " << name << std::endl;
}

} // namespace qiqi::test
