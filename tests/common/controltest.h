// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include "common/ui/dialog.h"
#include "common/ui/dlgutil.h"
#include "common/support/i18n.h"
#include "common/ui/dpi.h"
#include "common/ui/theme.h"
#include "common/ui/uiutil.h"
#include "common/ui/window.h"
#include "common/ui/controls.h"

#include <commctrl.h>
#include <cmath>
#include <memory>
#include <type_traits>

namespace qiqi::test::controltest {

void RunThemeTests();
void RunPaintTests();
void RunInfoDialogTests();

void TestFileDialogs(HWND owner);
void TestListViewColumns(HWND owner, HWND label);
void TestComboItemReplacement(HWND combo, HWND label);
void TestComboTextReadBounds(
    HWND combo, HDC dc, const FluentD2DThemeContext& d2d);

} // namespace qiqi::test::controltest
