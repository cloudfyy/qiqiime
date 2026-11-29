// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config.h"
#include "common/appcontainer.h"
#include "common/configclient.h"
#include "common/comobj.h"
#include "common/logger.h"
#include "common/RAII.h"
#include "common/skin.h"

#include <windows.h>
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

std::array<std::atomic<bool>, 2>
    g_sync_directory_publish_inflight{};

constexpr size_t SyncDirectoryInflightIndex(SharedDictionaryKind kind) noexcept {
    return kind == SharedDictionaryKind::SystemPrimaryDictionary ? 1u : 0u;
}

} // namespace

HRESULT SaveSharedDictionarySyncDirectoryToRegistry(
    SharedDictionaryKind kind,
    const std::filesystem::path& directory,
    const wchar_t* subkey,
    const GUID* commit_trace_id,
    const GUID* commit_activity_id,
    bool* changed) {
    if (!IsValidSharedDictionaryKind(kind)) return E_INVALIDARG;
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
        const auto value_name =
            std::wstring(
                SharedDictionarySyncDirectoryRegistryValue(
                    kind));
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

HRESULT SaveSharedDictionarySyncDirectory(
    SharedDictionaryKind kind,
    const std::filesystem::path& directory,
    const wchar_t* subkey) {
    if (!IsValidSharedDictionaryKind(kind)) return E_INVALIDARG;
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
        if (!IsValidSharedDictionaryKind(kind)) {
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
    if (!IsValidSharedDictionaryKind(kind)) return E_INVALIDARG;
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
