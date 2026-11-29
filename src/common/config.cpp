// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config.h"
#include "common/appcontainer.h"
#include "common/configclient.h"
#include "common/comobj.h"
#include "common/fileutil.h"
#include "common/logger.h"
#include "common/RAII.h"
#include "common/skin.h"

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <gsl/gsl>
#include <array>
#include <atomic>
#include <new>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace qiqi {

namespace {

static_assert(
    std::is_nothrow_move_constructible_v<
        QiQiConfig>);
static_assert(
    std::is_nothrow_move_assignable_v<
        QiQiConfig>);

std::filesystem::path ResolveDefaultUserFilePath(std::wstring_view file_name) {
    const std::filesystem::path app_dir = GetAppDataDirectory();
    if (app_dir.empty()) {
        return std::filesystem::path(file_name);
    }
    return app_dir / file_name;
}

HRESULT ApplyAppContainerReadAccess(
    HKEY key,
    const std::vector<std::wstring>&
        package_sids) {
    // Preserve broad package groups and add the exact SearchHost package
    // identities, which LPAC tokens use even when broad package groups are absent.
    PACL old_dacl = nullptr;
    PSECURITY_DESCRIPTOR sd_raw = nullptr;
    const DWORD security_error = ::GetSecurityInfo(
            key,
            SE_REGISTRY_KEY,
            DACL_SECURITY_INFORMATION,
            nullptr,
            nullptr,
            &old_dacl,
            nullptr,
            &sd_raw);
    if (security_error != ERROR_SUCCESS) {
        QIQI_LOG_WARN(
            "ApplyAppContainerReadAccess::"
            "GetSecurityInfo failed "
            "(error={})",
            security_error);
        return HRESULT_FROM_WIN32(
            security_error);
    }
    const ScopedLocalAlloc sd_guard(sd_raw);

    std::vector<std::wstring> sid_texts{
        L"S-1-15-2-1",
        L"S-1-15-2-2",
    };
    sid_texts.insert(
        sid_texts.end(),
        package_sids.begin(),
        package_sids.end());
    std::vector<PSID> sids;
    std::vector<ScopedLocalAlloc> sid_owners;
    sids.reserve(sid_texts.size());
    sid_owners.reserve(sid_texts.size());
    for (const auto& sid_text :
         sid_texts) {
        PSID sid = nullptr;
        if (!::ConvertStringSidToSidW(
                sid_text.c_str(),
                &sid)) {
            const HRESULT result =
                HRESULT_FROM_WIN32(
                    ::GetLastError());
            QIQI_LOG_WARN(
                "ApplyAppContainerReadAccess::"
                "ConvertStringSidToSidW failed "
                "(hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    result));
            return result;
        }
        sid_owners.emplace_back(sid);
        sids.push_back(sid);
    }

    if (sids.empty()) {
        return E_UNEXPECTED;
    }
    std::vector<EXPLICIT_ACCESS_W> ea(
        sids.size());
    for (size_t index = 0;
         index < sids.size();
         ++index) {
        auto& entry = ea.at(index);
        entry.grfAccessPermissions = KEY_READ;
        entry.grfAccessMode = GRANT_ACCESS;
        entry.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        entry.Trustee.TrusteeType =
            TRUSTEE_IS_GROUP;
        entry.Trustee.ptstrName =
            static_cast<LPWSTR>(
                gsl::at(
                    sids,
                    index));
    }

    PACL new_dacl = nullptr;
    const DWORD acl_error =
        ::SetEntriesInAclW(
            gsl::narrow_cast<ULONG>(
                ea.size()),
            ea.data(),
            old_dacl,
            &new_dacl);
    if (acl_error != ERROR_SUCCESS) {
        QIQI_LOG_WARN("ApplyAppContainerReadAccess::SetEntriesInAclW failed (error={})", acl_error);
        return HRESULT_FROM_WIN32(
            acl_error);
    }
    if (!new_dacl) {
        QIQI_LOG_ERROR(
            "ApplyAppContainerReadAccess::"
            "SetEntriesInAclW returned an "
            "empty DACL");
        return E_UNEXPECTED;
    }
    const ScopedLocalAlloc dacl_guard(new_dacl);
    const DWORD error =
        ::SetSecurityInfo(
            key,
            SE_REGISTRY_KEY,
            DACL_SECURITY_INFORMATION,
            nullptr,
            nullptr,
            new_dacl,
            nullptr);
    if (error != ERROR_SUCCESS) {
        QIQI_LOG_WARN(
            "ApplyAppContainerReadAccess::"
            "SetSecurityInfo failed "
            "(error={})",
            error);
        return HRESULT_FROM_WIN32(
            error);
    }
    return S_OK;
}

std::array<std::atomic<bool>, 2>
    g_sync_directory_publish_inflight{};

constexpr std::wstring_view SyncDirectoryRegistryValue(SharedDictionaryKind kind) noexcept {
    return kind == SharedDictionaryKind::SystemPrimaryDictionary
        ? std::wstring_view(L"PrimaryDictSyncDirectory")
        : std::wstring_view(L"UserDictSyncDirectory");
}

constexpr bool ValidSharedDictionaryKind(SharedDictionaryKind kind) noexcept {
    return kind == SharedDictionaryKind::UserDictionary ||
        kind == SharedDictionaryKind::SystemPrimaryDictionary;
}

constexpr size_t SyncDirectoryInflightIndex(SharedDictionaryKind kind) noexcept {
    return kind == SharedDictionaryKind::SystemPrimaryDictionary ? 1u : 0u;
}

} // namespace

bool IsProcessAppContainer() noexcept {
    ScopedKernelHandle token;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, token.Put())) {
        return false;
    }
    DWORD is_app_container = 0;
    DWORD ret_len = 0;
    if (::GetTokenInformation(
            token.Get(),
            TokenIsAppContainer,
            &is_app_container,
            sizeof(is_app_container),
            &ret_len)) {
        return is_app_container != 0;
    }
    return false;
}

std::filesystem::path GetDefaultUserDictPath() {
    return ResolveDefaultUserFilePath(L"user_dict.txt");
}

std::filesystem::path GetDefaultPhraseFreqPath() {
    return ResolveDefaultUserFilePath(L"phrase_freq.qfreq");
}

std::filesystem::path GetSyncChannelDirectoryForFile(const std::filesystem::path& file_path) {
    if (file_path.empty()) {
        return {};
    }
    std::error_code ec;
    std::filesystem::path abs_path = std::filesystem::absolute(file_path, ec);
    if (ec || abs_path.empty()) {
        abs_path = file_path;
    }
    return std::filesystem::path(abs_path.wstring() + L".sync");
}

std::filesystem::path ResolveBundledDataFile(
    const std::filesystem::path& dll_dir, std::wstring_view file_name) {
    if (dll_dir.empty() || file_name.empty()) {
        return std::filesystem::path(file_name);
    }
    std::error_code ec;
    const std::filesystem::path direct = dll_dir / file_name;
    if (std::filesystem::exists(direct, ec)) {
        return direct;
    }
    if (dll_dir.has_parent_path()) {
        const std::filesystem::path parent_dir = dll_dir.parent_path();
        const std::filesystem::path shared_data = parent_dir / L"data" / file_name;
        if (std::filesystem::exists(shared_data, ec)) {
            return shared_data;
        }
        const std::filesystem::path shared_parent = parent_dir / file_name;
        if (std::filesystem::exists(shared_parent, ec)) {
            return shared_parent;
        }
    }
    return direct;
}

std::filesystem::path ResolveConfiguredDictionaryPath(
    const std::filesystem::path& module_dir,
    std::wstring_view configured_path) {
    if (configured_path.empty()) {
        return {};
    }
    std::filesystem::path resolved(configured_path);
    if (resolved.is_relative() && !module_dir.empty()) {
        resolved = ResolveBundledDataFile(module_dir, configured_path);
    }
    return resolved;
}

HRESULT EnsureConfigAppContainerReadAccessImpl(
    const wchar_t* subkey) {
    ScopedRegKey key;
    HRESULT open_result =
        OpenConfigRegistryKeyResult(
            key.Put(),
            KEY_READ |
                WRITE_DAC |
                READ_CONTROL,
            subkey);
    if (FAILED(open_result)) {
        return open_result;
    }
    std::vector<std::wstring>
        package_sids;
    const HRESULT discovery =
        DiscoverWindowsSearchPackageSids(
            package_sids);
    if (FAILED(discovery)) {
        return discovery;
    }
    HRESULT result =
        ApplyAppContainerReadAccess(
            key.Get(),
            package_sids);
    if (FAILED(result)) {
        return result;
    }
    ScopedRegKey skins;
    const LSTATUS open_skins =
        ::RegOpenKeyExW(
            key.Get(),
            L"Skins",
            0,
            KEY_READ |
                WRITE_DAC |
                READ_CONTROL,
            skins.Put());
    if (open_skins ==
        ERROR_FILE_NOT_FOUND) {
        return S_OK;
    }
    if (open_skins != ERROR_SUCCESS) {
        return HRESULT_FROM_WIN32(
            open_skins);
    }
    result =
        ApplyAppContainerReadAccess(
            skins.Get(),
            package_sids);
    if (FAILED(result)) {
        return result;
    }

    std::wstring active_catalog;
    result =
        ReadRegistryStringResult(
            skins.Get(),
            L"ActiveCatalog",
            active_catalog);
    if (result ==
        HRESULT_FROM_WIN32(
            ERROR_FILE_NOT_FOUND)) {
        return S_OK;
    }
    if (FAILED(result)) {
        return result;
    }
    ScopedRegKey catalogs;
    const LSTATUS open_catalogs =
        ::RegOpenKeyExW(
            skins.Get(),
            L"Catalogs",
            0,
            KEY_READ |
                WRITE_DAC |
                READ_CONTROL,
            catalogs.Put());
    if (open_catalogs !=
        ERROR_SUCCESS) {
        return HRESULT_FROM_WIN32(
            open_catalogs);
    }
    result =
        ApplyAppContainerReadAccess(
            catalogs.Get(),
            package_sids);
    if (FAILED(result)) {
        return result;
    }

    ScopedRegKey catalog;
    const LSTATUS open_catalog =
        ::RegOpenKeyExW(
            catalogs.Get(),
            active_catalog.c_str(),
            0,
            KEY_READ |
                WRITE_DAC |
                READ_CONTROL,
            catalog.Put());
    if (open_catalog !=
        ERROR_SUCCESS) {
        return HRESULT_FROM_WIN32(
            open_catalog);
    }
    result =
        ApplyAppContainerReadAccess(
            catalog.Get(),
            package_sids);
    if (FAILED(result)) {
        return result;
    }

    for (const auto& builtin :
         GetBuiltinImeSkins()) {
        const std::wstring skin_id =
            Utf8ToWide(
                ImeSkinIdToString(
                    builtin.id));
        ScopedRegKey skin;
        const LSTATUS open_skin =
            ::RegOpenKeyExW(
                catalog.Get(),
                skin_id.c_str(),
                0,
                KEY_READ |
                    WRITE_DAC |
                    READ_CONTROL,
                skin.Put());
        if (open_skin != ERROR_SUCCESS) {
            return HRESULT_FROM_WIN32(
                open_skin);
        }
        result =
            ApplyAppContainerReadAccess(
                skin.Get(),
                package_sids);
        if (FAILED(result)) {
            return result;
        }
        for (const wchar_t* variant :
             {L"Light", L"Dark"}) {
            ScopedRegKey palette;
            const LSTATUS open_palette =
                ::RegOpenKeyExW(
                    skin.Get(),
                    variant,
                    0,
                    KEY_READ |
                        WRITE_DAC |
                        READ_CONTROL,
                    palette.Put());
            if (open_palette !=
                ERROR_SUCCESS) {
                return HRESULT_FROM_WIN32(
                    open_palette);
            }
            result =
                ApplyAppContainerReadAccess(
                    palette.Get(),
                    package_sids);
            if (FAILED(result)) {
                return result;
            }
        }
    }
    return S_OK;
}

HRESULT EnsureConfigAppContainerReadAccess(
    const wchar_t* subkey) noexcept {
    try {
        return
            EnsureConfigAppContainerReadAccessImpl(
                subkey);
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "EnsureConfigAppContainerReadAccess "
            "allocation failed");
        return E_OUTOFMEMORY;
    } catch (
        const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    }
}

HRESULT SaveSharedDictionarySyncDirectoryToRegistry(
    SharedDictionaryKind kind,
    const std::filesystem::path& directory,
    const wchar_t* subkey,
    const GUID* commit_trace_id,
    const GUID* commit_activity_id,
    bool* changed) {
    if (!ValidSharedDictionaryKind(kind)) return E_INVALIDARG;
    if (changed) {
        *changed = false;
    }
    const auto save = [&]() -> HRESULT {
        if (IsProcessAppContainer()) return E_ACCESSDENIED;
        if (!directory.empty() && !directory.is_absolute()) return E_INVALIDARG;
        const std::wstring path = directory.wstring();
        if (!IsValidConfigRegistryString(
                path)) {
            return E_INVALIDARG;
        }
        ScopedKernelTransaction txn;
        if (!txn) return HRESULT_FROM_WIN32(txn.Error());
        ScopedRegKey key;
        const HRESULT open_result =
            OpenConfigRegistryKeyResult(
                key.Put(),
                KEY_READ | KEY_WRITE,
                subkey,
                txn.Get());
        if (FAILED(open_result)) {
            return open_result;
        }
        std::wstring previous;
        const auto value_name = std::wstring(SyncDirectoryRegistryValue(kind));
        const HRESULT read_hr =
            ReadRegistryStringResult(
                key.Get(),
                value_name.c_str(),
                previous);
        if (SUCCEEDED(read_hr) && previous == path) return S_OK;
        if (FAILED(read_hr) && read_hr != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) return read_hr;
        const HRESULT write_hr =
            WriteRegistryStringResult(
                key.Get(),
                value_name.c_str(),
                path);
        if (FAILED(write_hr)) return write_hr;
        uint64_t revision = 0;
        const HRESULT sequence_hr =
            BumpConfigRegistrySequenceResult(
                key.Get(),
                revision);
        if (FAILED(sequence_hr)) return sequence_hr;
        const HRESULT trace_hr =
            WriteConfigRegistryCommitTraceResult(
                key.Get(),
                revision,
                commit_trace_id,
                commit_activity_id);
        if (FAILED(trace_hr)) return trace_hr;
        key.Reset();
        if (!txn.Commit()) {
            return HRESULT_FROM_WIN32(
                txn.Error());
        }
        if (changed) {
            *changed = true;
        }
        return S_OK;
    };
    HRESULT hr = save();
    if (SUCCEEDED(hr)) {
        const HRESULT access_result =
            EnsureConfigAppContainerReadAccess(
                subkey);
        if (FAILED(access_result)) {
            QIQI_LOG_ERROR(
                "SaveUserDictSyncDirectory could "
                "not refresh AppContainer registry "
                "read access (hr=0x{:08X})",
                gsl::narrow_cast<unsigned long>(
                    access_result));
            hr = access_result;
        }
    }
    std::ignore = log::CheckHResult(hr, "SaveSharedDictionarySyncDirectory");
    return hr;
}

HRESULT LoadSharedDictionarySyncDirectoryFromRegistry(
    SharedDictionaryKind kind,
    std::filesystem::path& directory,
    const wchar_t* subkey) {
    if (!ValidSharedDictionaryKind(kind)) return E_INVALIDARG;
    directory.clear();
    ScopedRegKey key;
    const HRESULT open_result =
        OpenConfigRegistryKeyResult(
            key.Put(),
            KEY_READ,
            subkey);
    std::wstring path;
    HRESULT hr =
        SUCCEEDED(open_result)
            ? ReadRegistryStringResult(
                  key.Get(),
                  std::wstring(
                      SyncDirectoryRegistryValue(
                          kind))
                      .c_str(),
                  path)
            : open_result;
    if (SUCCEEDED(hr) && !path.empty()) {
        directory = std::filesystem::path(path);
        if (!directory.is_absolute()) {
            directory.clear();
            hr = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        }
    }
    std::ignore = log::CheckHResult(hr, "LoadSharedDictionarySyncDirectory");
    return hr;
}

HRESULT SaveUserDictSyncDirectoryToRegistry(
    const std::filesystem::path& directory,
    const wchar_t* subkey,
    const GUID* commit_trace_id,
    const GUID* commit_activity_id,
    bool* changed) {
    return SaveSharedDictionarySyncDirectoryToRegistry(
        SharedDictionaryKind::UserDictionary, directory, subkey,
        commit_trace_id, commit_activity_id, changed);
}

HRESULT LoadUserDictSyncDirectoryFromRegistry(
    std::filesystem::path& directory,
    const wchar_t* subkey) {
    return LoadSharedDictionarySyncDirectoryFromRegistry(
        SharedDictionaryKind::UserDictionary, directory, subkey);
}

HRESULT SaveSharedDictionarySyncDirectory(
    SharedDictionaryKind kind,
    const std::filesystem::path& directory,
    const wchar_t* subkey) {
    if (!ValidSharedDictionaryKind(kind)) return E_INVALIDARG;
    if (subkey ||
        HasConfigRegistrySubKeyOverride()) {
        const HRESULT result =
            SaveSharedDictionarySyncDirectoryToRegistry(
                kind, directory, subkey);
        return result;
    }
    config::Snapshot snapshot;
    const HRESULT result =
        config::CopyCachedSnapshot(snapshot);
    if (result != S_OK) {
        return result;
    }
    if (snapshot.revision == 0) {
        return E_UNEXPECTED;
    }
    const auto& published = kind == SharedDictionaryKind::SystemPrimaryDictionary
        ? snapshot.primary_dict_sync_directory : snapshot.user_dict_sync_directory;
    if (published == directory) {
        return S_OK;
    }
    auto& in_flight = g_sync_directory_publish_inflight.at(
        SyncDirectoryInflightIndex(kind));
    bool expected = false;
    if (!in_flight
             .compare_exchange_strong(
                 expected,
                 true,
                 std::memory_order_acq_rel)) {
        return S_OK;
    }
    try {
        const HRESULT submit_result =
            config::PublishSyncDirectoryAsync(
                {
                    snapshot.revision,
                    kind,
                    directory,
                },
                [&in_flight](HRESULT publish_result,
                   const config::Snapshot&) {
                    in_flight
                        .store(
                            false,
                            std::memory_order_release);
                    if (FAILED(
                            publish_result)) {
                        QIQI_LOG_ERROR(
                            "SaveUserDictSyncDirectory "
                            "broker publish failed "
                            "(hr=0x{:08X})",
                            gsl::narrow_cast<
                                unsigned long>(
                                    publish_result));
                    }
                });
        if (FAILED(submit_result)) {
            in_flight
                .store(
                    false,
                    std::memory_order_release);
        }
        return submit_result;
    } catch (const std::bad_alloc&) {
        in_flight
            .store(
                false,
                std::memory_order_release);
        return E_OUTOFMEMORY;
    }
}

HRESULT SaveSharedDictionarySyncDirectoryAndWait(
    SharedDictionaryKind kind,
    const std::filesystem::path& directory,
    const wchar_t* subkey) noexcept {
    try {
        if (!ValidSharedDictionaryKind(kind)) {
            return E_INVALIDARG;
        }
        if (subkey ||
            HasConfigRegistrySubKeyOverride()) {
            return SaveSharedDictionarySyncDirectoryToRegistry(
                kind, directory, subkey);
        }
        HRESULT published =
            HRESULT_FROM_WIN32(ERROR_RETRY);
        for (int attempt = 0;
             attempt < 4;
             ++attempt) {
            config::Snapshot snapshot;
            HRESULT result =
                config::CopyCachedSnapshot(snapshot);
            if (result == S_FALSE) {
                result =
                    config::ReadSnapshot(snapshot);
            }
            if (FAILED(result)) {
                return result;
            }
            if (result != S_OK ||
                snapshot.revision == 0) {
                return HRESULT_FROM_WIN32(
                    ERROR_NOT_READY);
            }
            const auto& current =
                kind == SharedDictionaryKind::
                    SystemPrimaryDictionary
                    ? snapshot
                        .primary_dict_sync_directory
                    : snapshot
                        .user_dict_sync_directory;
            if (current == directory) {
                return S_OK;
            }
            published =
                config::PublishSyncDirectory(
                    {
                        snapshot.revision,
                        kind,
                        directory,
                    },
                    snapshot);
            if (published == S_OK) {
                return S_OK;
            }
            if (published !=
                    HRESULT_FROM_WIN32(
                        ERROR_REVISION_MISMATCH) &&
                published !=
                    HRESULT_FROM_WIN32(
                        ERROR_LOCK_VIOLATION) &&
                published !=
                    HRESULT_FROM_WIN32(
                        ERROR_RETRY)) {
                return published;
            }
            ::SwitchToThread();
        }
        return published;
    } catch (const std::bad_alloc&) {
        std::ignore = log::CheckHResult(
            E_OUTOFMEMORY,
            "Save shared dictionary sync directory");
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        const HRESULT result =
            HRESULT_FROM_WIN32(
                ERROR_ARITHMETIC_OVERFLOW);
        std::ignore = log::CheckHResult(
            result,
            "Save shared dictionary sync directory");
        return result;
    } catch (...) {
        std::ignore = log::CheckHResult(
            E_UNEXPECTED,
            "Save shared dictionary sync directory");
        return E_UNEXPECTED;
    }
}

HRESULT LoadSharedDictionarySyncDirectory(
    SharedDictionaryKind kind,
    std::filesystem::path& directory,
    const wchar_t* subkey) {
    if (!ValidSharedDictionaryKind(kind)) return E_INVALIDARG;
    if (subkey ||
        HasConfigRegistrySubKeyOverride()) {
        return LoadSharedDictionarySyncDirectoryFromRegistry(kind, directory, subkey);
    }
    config::Snapshot snapshot;
    const HRESULT result =
        config::CopyCachedSnapshot(snapshot);
    if (result != S_OK) {
        directory.clear();
        return result;
    }
    if (snapshot.revision == 0) {
        directory.clear();
        config::ConfigReadRoute route{};
        const HRESULT routed = config::QueryProcessConfigReadRoute(route);
        if (!log::CheckHResult(routed, "LoadUserDictSyncDirectory::ConfigReadRoute")) return routed;
        if (route == config::ConfigReadRoute::BuiltinDefaults) {
            QIQI_LOG_CAT_INFO(log::Keyword::Sync, "User dictionary synchronization skipped (config route=builtin)");
            return S_FALSE;
        }
        std::ignore = log::CheckHResult(E_UNEXPECTED, "LoadUserDictSyncDirectory::SnapshotRevision");
        return E_UNEXPECTED;
    }
    directory = kind == SharedDictionaryKind::SystemPrimaryDictionary
        ? snapshot.primary_dict_sync_directory : snapshot.user_dict_sync_directory;
    return S_OK;
}

HRESULT SaveUserDictSyncDirectory(
    const std::filesystem::path& directory,
    const wchar_t* subkey) {
    return SaveSharedDictionarySyncDirectory(
        SharedDictionaryKind::UserDictionary, directory, subkey);
}

HRESULT LoadUserDictSyncDirectory(
    std::filesystem::path& directory,
    const wchar_t* subkey) {
    return LoadSharedDictionarySyncDirectory(
        SharedDictionaryKind::UserDictionary, directory, subkey);
}

bool SaveConfig(const QiQiConfig& config) noexcept {
    const HRESULT result =
        SaveConfigResult(config);
    return SUCCEEDED(result);
}

HRESULT SaveConfigResult(
    const QiQiConfig& config) noexcept {
    return SaveConfigResult(
        config,
        trace::CreateContext());
}

HRESULT SaveConfigResult(
    const QiQiConfig& config,
    const trace::Context& trace) noexcept {
    if (HasConfigRegistrySubKeyOverride()) {
        const HRESULT save_result =
            SaveConfigToRegistryResult(
            config,
            GetActiveConfigRegistrySubKey());
        if (SUCCEEDED(save_result)) {
            std::ignore =
                BroadcastStandaloneGlobalCompartmentIncrement(
                    kGuidCompartmentConfigVersion);
        }
        return save_result;
    }
    config::Snapshot snapshot;
    HRESULT result =
        config::CopyCachedSnapshot(snapshot);
    if (result == S_FALSE) {
        const trace::Context read_trace =
            trace::CreateChildContext(
                trace);
        result =
            config::ReadSnapshot(
                read_trace,
                snapshot);
    }
    if (FAILED(result) ||
        snapshot.revision == 0) {
        QIQI_LOG_ERROR(
            "SaveConfig: broker snapshot "
            "unavailable (hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                FAILED(result)
                    ? result
                    : E_UNEXPECTED));
        return FAILED(result)
            ? result
            : E_UNEXPECTED;
    }
    result = config::SaveSnapshot(
        {
            snapshot.revision,
            config,
        },
        trace,
        snapshot);
    if (FAILED(result)) {
        QIQI_LOG_ERROR(
            "SaveConfig: broker save failed "
            "(hr=0x{:08X})",
            gsl::narrow_cast<unsigned long>(
                result));
    }
    return result;
}

QiQiConfig LoadConfig(void* /*module_handle*/) noexcept {
    QiQiConfig cfg{};
    if (HasConfigRegistrySubKeyOverride()) {
        if (LoadConfigFromRegistry(
                cfg,
                nullptr,
                GetActiveConfigRegistrySubKey())) {
            return cfg;
        }
        std::ignore =
            SaveConfigToRegistry(
                cfg,
                GetActiveConfigRegistrySubKey());
        return cfg;
    }

    config::Snapshot snapshot;
    HRESULT result =
        config::CopyCachedSnapshot(snapshot);
    if (result != S_OK) {
        result =
            config::ReadSnapshot(snapshot);
    }
    if (SUCCEEDED(result)) {
        QIQI_LOG_INFO(
            "Loaded user configuration "
            "from broker "
            "(dict={}, page_size={}, "
            "revision={})",
            PrimaryDictToString(
                snapshot.value.primary_dict),
            snapshot.value.page_size,
            snapshot.revision);
        return std::move(snapshot.value);
    }
    QIQI_LOG_WARN(
        "LoadConfig: using last safe "
        "in-memory defaults because broker "
        "read failed (hr=0x{:08X})",
        gsl::narrow_cast<unsigned long>(
            result));
    return cfg;
}

} // namespace qiqi
