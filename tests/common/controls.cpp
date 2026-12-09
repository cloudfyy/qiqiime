// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/controltest.h"
#include "common/core/test.h"

namespace qiqi::test {

void RunD2DControlsTests() {
    RunCommonTestStage(
        "d2d-theme",
        controltest::RunThemeTests);
    RunCommonTestStage(
        "d2d-paint",
        controltest::RunPaintTests);
    RunCommonTestStage(
        "d2d-info-dialog",
        controltest::RunInfoDialogTests);
}

} // namespace qiqi::test
