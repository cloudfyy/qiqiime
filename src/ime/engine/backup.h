// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/storage/backup.h"
#include "ime/engine/dictruntime.h"

namespace qiqi {

class CompleteBackup final {
public:
    CompleteBackup(
        const std::filesystem::path& module_dir,
        const std::filesystem::path& user_dict_path = {},
        const std::filesystem::path& phrase_freq_path = {},
        bool use_data_broker = false);

    HRESULT CreateFileResult(const std::filesystem::path& path, const QiQiConfig& saved_config);
    BackupRestoreResult RestoreFile(
        const std::filesystem::path& path, BackupConflictMode mode);

private:
    void ResolveUserDictionary(const QiQiConfig& config);
    HRESULT ReloadStateResult(const QiQiConfig& config);

    DictionaryRuntime runtime_;
    std::filesystem::path module_dir_;
    std::filesystem::path user_dict_path_;
    std::filesystem::path phrase_freq_path_;
    std::filesystem::path active_primary_path_;
    PrimaryDict active_primary_ = PrimaryDict::Jidian;
    bool publish_user_dict_directory_ = false;
};

} // namespace qiqi
