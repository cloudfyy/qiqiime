// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config/cfgsync.h"

#include "common/platform/appcontainer.h"
#include "common/config/cfgreg.h"
#include "common/log/logger.h"
#include "common/support/RAII.h"
#include "common/appearance/skin.h"

#include <gsl/gsl>

#include <filesystem>
#include <string>

namespace qiqi {

HRESULT
SaveSharedDictionarySyncDirectoryToRegistry(
    SharedDictionaryKind kind,
    const std::filesystem::path&
        directory,
    const wchar_t* subkey,
    const GUID* commit_trace_id,
    const GUID* commit_activity_id,
    bool* changed) {
    if (!IsValidSharedDictionaryKind(
            kind)) {
        return E_INVALIDARG;
    }
    const detail::
        ScopedConfigRegistryWrite
        registry_write;
    if (changed) {
        *changed = false;
    }
    const auto save =
        [&]() -> HRESULT {
            if (IsProcessAppContainer()) {
                return E_ACCESSDENIED;
            }
            if (!directory.empty() &&
                !directory.is_absolute()) {
                return E_INVALIDARG;
            }
            const std::wstring path =
                directory.wstring();
            if (!IsValidConfigRegistryString(
                    path)) {
                return E_INVALIDARG;
            }
            ScopedKernelTransaction
                transaction;
            if (!transaction) {
                return HRESULT_FROM_WIN32(
                    transaction.Error());
            }
            ScopedRegKey key;
            const HRESULT open_result =
                OpenConfigRegistryKeyResult(
                    key.Put(),
                    KEY_READ | KEY_WRITE,
                    subkey,
                    transaction.Get());
            if (FAILED(open_result)) {
                return open_result;
            }
            std::wstring previous;
            const std::wstring value_name =
                std::wstring(
                    SharedDictionarySyncDirectoryRegistryValue(
                        kind));
            const HRESULT read_result =
                ReadRegistryStringResult(
                    key.Get(),
                    value_name.c_str(),
                    previous);
            if (SUCCEEDED(read_result) &&
                previous == path) {
                return S_OK;
            }
            if (FAILED(read_result) &&
                read_result !=
                    HRESULT_FROM_WIN32(
                        ERROR_FILE_NOT_FOUND)) {
                return read_result;
            }
            const HRESULT write_result =
                WriteRegistryStringResult(
                    key.Get(),
                    value_name.c_str(),
                    path);
            if (FAILED(write_result)) {
                return write_result;
            }
            uint64_t revision = 0;
            const HRESULT sequence_result =
                BumpConfigRegistrySequenceResult(
                    key.Get(),
                    revision);
            if (FAILED(sequence_result)) {
                return sequence_result;
            }
            const HRESULT trace_result =
                WriteConfigRegistryCommitTraceResult(
                    key.Get(),
                    revision,
                    commit_trace_id,
                    commit_activity_id);
            if (FAILED(trace_result)) {
                return trace_result;
            }
            key.Reset();
            if (!transaction.Commit()) {
                return HRESULT_FROM_WIN32(
                    transaction.Error());
            }
            if (changed) {
                *changed = true;
            }
            return S_OK;
        };
    HRESULT result = save();
    if (SUCCEEDED(result)) {
        const HRESULT access_result =
            EnsureConfigAppContainerReadAccess(
                subkey);
        if (FAILED(access_result)) {
            QIQI_LOG_ERROR(
                "SaveUserDictSyncDirectory could "
                "not refresh AppContainer registry "
                "read access (hr=0x{:08X})",
                gsl::narrow_cast<
                    unsigned long>(
                        access_result));
            result = access_result;
        }
    }
    std::ignore =
        log::CheckHResult(
            result,
            "SaveSharedDictionarySyncDirectory");
    return result;
}

HRESULT
SaveUserDictSyncDirectoryToRegistry(
    const std::filesystem::path&
        directory,
    const wchar_t* subkey,
    const GUID* commit_trace_id,
    const GUID* commit_activity_id,
    bool* changed) {
    return
        SaveSharedDictionarySyncDirectoryToRegistry(
            SharedDictionaryKind::
                UserDictionary,
            directory,
            subkey,
            commit_trace_id,
            commit_activity_id,
            changed);
}

} // namespace qiqi
