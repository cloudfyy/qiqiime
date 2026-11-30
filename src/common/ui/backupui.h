// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/storage/backup.h"

namespace qiqi {

std::optional<BackupConflictMode>
PromptBackupRestoreConflictMode(
    HWND owner,
    UiLanguage language) noexcept;
std::wstring FormatBackupRestoreMessage(
    const BackupRestoreResult& result,
    UiLanguage language);

} // namespace qiqi
