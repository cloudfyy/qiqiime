// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <filesystem>

namespace qiqi {

class DictionaryRuntime;

namespace dictionary_publish {

HRESULT UserSyncDirectory(const std::filesystem::path& directory);
HRESULT PrimarySyncDirectory(const std::filesystem::path& directory) noexcept;
void ConfigurePublishers(DictionaryRuntime& runtime) noexcept;
HRESULT InitializeUserSharing(DictionaryRuntime& runtime);

} // namespace dictionary_publish
} // namespace qiqi
