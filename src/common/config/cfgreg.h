// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgschema.h"
#include "common/support/dicttypes.h"
#include "common/support/RAII.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <windows.h>

namespace qiqi {

namespace detail {

// Config, dictionary sync-directory, and skin writers share one transacted registry key.
inline SRWLOCK
    g_config_registry_write_lock{};

class ScopedConfigRegistryWrite final {
public:
    ScopedConfigRegistryWrite() noexcept = default;
    ScopedConfigRegistryWrite(
        const ScopedConfigRegistryWrite&) =
        delete;
    ScopedConfigRegistryWrite& operator=(
        const ScopedConfigRegistryWrite&) =
        delete;
    ScopedConfigRegistryWrite(
        ScopedConfigRegistryWrite&&) =
        delete;
    ScopedConfigRegistryWrite& operator=(
        ScopedConfigRegistryWrite&&) =
        delete;

private:
    ScopedSrwExclusiveLock
        lock_{g_config_registry_write_lock};
};

} // namespace detail

inline constexpr const wchar_t*
    kDefaultConfigRegSubKey =
        L"Software\\QiQiIME";
inline constexpr size_t
    kMaxConfigRegistryStringBytes =
        4096;
inline constexpr const wchar_t* kLauncherRunSubkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr const wchar_t* kLauncherRunValue = L"QiQiIMEBrokerLauncher";

struct LauncherLogonRegistration {
    std::filesystem::path executable;
    const wchar_t* run_subkey = kLauncherRunSubkey;
};

constexpr bool IsValidConfigRegistryString(
    std::wstring_view value) noexcept {
    return value.size() <
        kMaxConfigRegistryStringBytes /
            sizeof(wchar_t);
}

constexpr bool IsValidSharedDictionaryKind(
    SharedDictionaryKind kind) noexcept {
    return kind ==
            SharedDictionaryKind::
                UserDictionary ||
        kind ==
            SharedDictionaryKind::
                SystemPrimaryDictionary;
}

constexpr std::wstring_view
SharedDictionarySyncDirectoryRegistryValue(
    SharedDictionaryKind kind) noexcept {
    return kind ==
            SharedDictionaryKind::
                SystemPrimaryDictionary
        ? std::wstring_view(
              L"PrimaryDictSyncDirectory")
        : std::wstring_view(
              L"UserDictSyncDirectory");
}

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
HRESULT ReadRestrictedAppPersistence(bool& enabled, const wchar_t* subkey = nullptr) noexcept;
HRESULT RequireRestrictedAppPersistence(const wchar_t* subkey = nullptr) noexcept;
HRESULT RemoveLegacyLauncherRunRegistration(
    const LauncherLogonRegistration& registration,
    HANDLE transaction = nullptr) noexcept;
HRESULT BumpConfigRegistrySequenceResult(
    HKEY key) noexcept;
HRESULT BumpConfigRegistrySequenceResult(
    HKEY key,
    uint64_t& revision) noexcept;
HRESULT
WriteConfigRegistryCommitTraceResult(
    HKEY key,
    uint64_t revision,
    const GUID* commit_trace_id,
    const GUID* commit_activity_id) noexcept;

HRESULT SaveConfigToRegistryResult(
    const QiQiConfig& config,
    const wchar_t* subkey = nullptr,
    const GUID* commit_trace_id = nullptr,
    const GUID* commit_activity_id =
        nullptr,
    const LauncherLogonRegistration* logon_registration = nullptr,
    std::optional<uint64_t> expected_revision = std::nullopt) noexcept;
bool SaveConfigToRegistry(
    const QiQiConfig& config,
    const wchar_t* subkey =
        nullptr) noexcept;
HRESULT LoadConfigCommitTraceFromRegistry(
    GUID& trace_id,
    GUID& activity_id,
    uint64_t& revision,
    const wchar_t* subkey =
        nullptr) noexcept;
bool LoadConfigFromRegistry(
    QiQiConfig& out_config,
    uint64_t* out_sequence = nullptr,
    const wchar_t* subkey =
        nullptr) noexcept;
HRESULT ReadRegistryConfigSequence(uint64_t& sequence, const wchar_t* subkey = nullptr) noexcept;
uint64_t QueryRegistryConfigSequence(
    const wchar_t* subkey =
        nullptr) noexcept;
HRESULT
LoadSharedDictionarySyncDirectoryFromRegistry(
    SharedDictionaryKind kind,
    std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);
HRESULT
LoadUserDictSyncDirectoryFromRegistry(
    std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);

} // namespace qiqi
