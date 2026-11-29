// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/cfgschema.h"
#include "common/dicttypes.h"
#include "common/trace.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include <windows.h>

namespace qiqi {

std::filesystem::path ResolveConfiguredDictionaryPath(
    const std::filesystem::path& module_dir,
    std::wstring_view configured_path);

inline constexpr const wchar_t* kDefaultConfigRegSubKey =
    L"Software\\QiQiIME";

void SetConfigRegistrySubKeyOverrideForTest(
    const wchar_t* subkey_or_null) noexcept;
const wchar_t*
GetActiveConfigRegistrySubKey() noexcept;
bool HasConfigRegistrySubKeyOverride() noexcept;

HRESULT OpenConfigRegistryKeyResult(
    HKEY* key,
    REGSAM access,
    const wchar_t* subkey = nullptr,
    HANDLE transaction = nullptr) noexcept;
HRESULT WriteRegistryDwordResult(
    HKEY key,
    const wchar_t* name,
    DWORD value) noexcept;
HRESULT ReadRegistryDwordResult(
    HKEY key,
    const wchar_t* name,
    DWORD& value) noexcept;
HRESULT WriteRegistryStringResult(
    HKEY key,
    const wchar_t* name,
    std::wstring_view value) noexcept;
HRESULT ReadRegistryStringResult(
    HKEY key,
    const wchar_t* name,
    std::wstring& value);
HRESULT BumpConfigRegistrySequenceResult(
    HKEY key) noexcept;

HRESULT SaveConfigToRegistryResult(
    const QiQiConfig& config,
    const wchar_t* subkey = nullptr,
    const GUID* commit_trace_id = nullptr,
    const GUID* commit_activity_id =
        nullptr) noexcept;
HRESULT LoadConfigCommitTraceFromRegistry(
    GUID& trace_id,
    GUID& activity_id,
    uint64_t& revision,
    const wchar_t* subkey = nullptr) noexcept;
HRESULT EnsureConfigAppContainerReadAccess(
    const wchar_t* subkey = nullptr) noexcept;
bool SaveConfigToRegistry(
    const QiQiConfig& config,
    const wchar_t* subkey = nullptr) noexcept;
bool LoadConfigFromRegistry(
    QiQiConfig& out_config,
    uint64_t* out_sequence = nullptr,
    const wchar_t* subkey = nullptr) noexcept;
uint64_t QueryRegistryConfigSequence(
    const wchar_t* subkey = nullptr) noexcept;

HRESULT SaveUserDictSyncDirectory(
    const std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);
HRESULT LoadUserDictSyncDirectory(
    std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);
HRESULT SaveUserDictSyncDirectoryToRegistry(
    const std::filesystem::path& directory,
    const wchar_t* subkey = nullptr,
    const GUID* commit_trace_id = nullptr,
    const GUID* commit_activity_id =
        nullptr,
    bool* changed = nullptr);
HRESULT LoadUserDictSyncDirectoryFromRegistry(
    std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);
HRESULT SaveSharedDictionarySyncDirectory(
    SharedDictionaryKind kind,
    const std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);
HRESULT
SaveSharedDictionarySyncDirectoryAndWait(
    SharedDictionaryKind kind,
    const std::filesystem::path& directory,
    const wchar_t* subkey = nullptr) noexcept;
HRESULT LoadSharedDictionarySyncDirectory(
    SharedDictionaryKind kind,
    std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);
HRESULT
SaveSharedDictionarySyncDirectoryToRegistry(
    SharedDictionaryKind kind,
    const std::filesystem::path& directory,
    const wchar_t* subkey = nullptr,
    const GUID* commit_trace_id = nullptr,
    const GUID* broker_activity_id = nullptr,
    bool* changed = nullptr);
HRESULT
LoadSharedDictionarySyncDirectoryFromRegistry(
    SharedDictionaryKind kind,
    std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);

bool IsProcessAppContainer() noexcept;

std::filesystem::path
GetDefaultUserDictPath();
std::filesystem::path
GetDefaultPhraseFreqPath();
std::filesystem::path
GetSyncChannelDirectoryForFile(
    const std::filesystem::path&
        file_path);
std::filesystem::path ResolveBundledDataFile(
    const std::filesystem::path& dll_dir,
    std::wstring_view file_name);

QiQiConfig LoadConfig(
    void* module_handle = nullptr) noexcept;
bool SaveConfig(
    const QiQiConfig& config) noexcept;
HRESULT SaveConfigResult(
    const QiQiConfig& config) noexcept;
HRESULT SaveConfigResult(
    const QiQiConfig& config,
    const trace::Context& trace) noexcept;

} // namespace qiqi
