// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include "common/config/config.h"
#include "ime/tsf/mocks.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/support/sound.h"
#include "common/platform/fileutil.h"
#include "ime/tsf/dispattr.h"
#include "ime/tsf/editsession.h"
#include "ime/svc/lifecycle.h"
#include "ime/svc/service.h"
#include "ime/tsf/trace.h"

#include <cstdlib>
#include <chrono>
#include <commctrl.h>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <regex>
#include <thread>
#include <tuple>
#include <utility>

namespace qiqi::test::service_cases {

void TestModeSwitchCompositionPolicy(
    gsl::not_null<QiQiTextService*> service, gsl::not_null<MockTfThreadMgr*> manager, bool commit);
void TestShiftTapTracking();
void TestCapsLockModeSwitch();
void TestPreferredTouchKeyboardLayout();
void TestInputMethodSwitchCompositionPolicy();
void TestFocusChangeCompositionPolicy();
void TestCodeCompletionConfigReload();
void TestAsyncPrimaryDictionaryPublishAfterConfigChange();
void TestActivationRestoresConfiguredInputMode();
void TestFunctionalLimitationNotifications();
void TestExplicitDictionaryFailureNotifications();
void TestSkinConfigReloadPreservesInput();
void TestFocusPerformanceLogs();
void TestProcessDictCacheLifetime();
void TestDictionarySharingAndLegacyRegistryIgnored();
void TestPreservedKeyRegistrationLifetime(gsl::not_null<QiQiTextService*> service);
void TestQiQiTextServiceLifecycleAndKeyFlow();
void TestQiQiTextServiceLayoutFlow();
void TestQiQiTextServiceSkinReloadFlow();

} // namespace qiqi::test::service_cases
