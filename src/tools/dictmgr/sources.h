// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/RAII.h"
#include "common/config/config.h"

namespace qiqi::dict_manager {

class DictManagerModel;

enum class ImportSourcesControl {
    List = 1200,
    Name,
    Save,
    Forget,
    Refresh,
    Description,
    Status,
    RemoveEntries,
};

// The model must outlive the returned window.
HRESULT CreateImportSourcesWindow(
    HINSTANCE instance, HWND owner, DictManagerModel& model, UiLanguage language, ScopedWindow& output);
bool ShowImportSourcesDialog(HINSTANCE instance, HWND owner, DictManagerModel& model, UiLanguage language);

} // namespace qiqi::dict_manager
