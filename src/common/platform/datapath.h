// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <filesystem>
#include <string_view>

namespace qiqi {

std::filesystem::path
ResolveConfiguredDictionaryPath(
    const std::filesystem::path&
        module_dir,
    std::wstring_view configured_path);
std::filesystem::path
GetDefaultUserDictPath() noexcept;
std::filesystem::path
GetDefaultPhraseFreqPath() noexcept;
HRESULT GetDefaultUserDictPathResult(std::filesystem::path& output) noexcept;
HRESULT GetDefaultPhraseFreqPathResult(std::filesystem::path& output) noexcept;
std::filesystem::path
GetManagedRestoredPrimaryPath(
    const std::filesystem::path&
        user_dict_path,
    bool binary);
std::filesystem::path
GetSyncChannelDirectoryForFile(
    const std::filesystem::path&
        file_path);
std::filesystem::path
ResolveBundledDataFile(
    const std::filesystem::path&
        dll_dir,
    std::wstring_view file_name);

} // namespace qiqi
