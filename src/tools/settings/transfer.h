// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "tools/settings/window.h"
#include "common/ui/backupui.h"
#include "common/ui/dlgutil.h"
#include "common/storage/backup.h"

namespace qiqi::settings_detail {

using BackupRestoreModeChooser =
    std::optional<BackupConflictMode>(*)(HWND, UiLanguage) noexcept;

// Queue complete ZIP backup/restore work and apply UI results after worker completion.
// S_OK reports successful queueing; the final HRESULT is shown on completion.
HRESULT RestoreSettingsBackup(
    HWND hwnd,
    const std::filesystem::path& path,
    BackupRestoreModeChooser chooser =
        &PromptBackupRestoreConflictMode);
HRESULT ExportSettingsBackup(HWND hwnd, const std::filesystem::path& path);
void PromptSettingsBackupTransfer(
    HWND hwnd, bool importing, const dialog_detail::FileDialogApi& api = {});

} // namespace qiqi::settings_detail
