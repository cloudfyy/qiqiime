// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictpublish.h"

#include "common/config/config.h"
#include "common/log/logger.h"
#include "common/platform/appcontainer.h"
#include "common/storage/datawire.h"
#include "ime/engine/dictruntime.h"

#include <new>
#include <stdexcept>

namespace qiqi::dictionary_publish {

HRESULT UserSyncDirectory(const std::filesystem::path& directory) {
    return SaveUserDictSyncDirectory(directory);
}

HRESULT PrimarySyncDirectory(const std::filesystem::path& directory) noexcept {
    return SaveSharedDictionarySyncDirectoryAndWait(
        SharedDictionaryKind::SystemPrimaryDictionary,
        directory);
}

void ConfigurePublishers(DictionaryRuntime& runtime) noexcept {
    runtime.SetUserDirectoryPublisher(UserSyncDirectory);
    runtime.SetPrimaryDirectoryPublisher(PrimarySyncDirectory);
}

HRESULT PublishConfiguredPrimaryDictionary(
    const QiQiConfig& config,
    const std::filesystem::path&
        module_directory) noexcept {
    try {
        if (IsProcessAppContainer()) {
            return S_FALSE;
        }
        DictionaryRuntime publisher;
        ConfigurePublishers(publisher);
        bool use_broker = false;
        if (ShouldUseDataBrokerForAuthoritativeWrites()) {
            const HRESULT queried =
                data::CanApply(use_broker);
            if (FAILED(queried)) {
                return queried;
            }
        }
        publisher.SetDataBrokerEnabled(
            use_broker);
        if (!use_broker) {
            const auto loaded =
                publisher
                    .LoadConfiguredPrimaryDictionaries(
                        config,
                        module_directory,
                        false);
            if (FAILED(loaded.hr) &&
                !loaded.used_fallback) {
                return loaded.hr;
            }
        }
        return publisher
            .PublishPrimaryDictionarySnapshotResult();
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    } catch (...) {
        std::ignore =
            log::CheckHResult(
                E_UNEXPECTED,
                "PublishConfiguredPrimaryDictionary");
        return E_UNEXPECTED;
    }
}

HRESULT InitializeUserSharing(DictionaryRuntime& runtime) {
    std::filesystem::path shared_directory;
    HRESULT shared_status = S_OK;
    if (IsProcessAppContainer()) {
        shared_status = LoadUserDictSyncDirectory(shared_directory);
    }
    return runtime.InitializeUserDictionarySharing(shared_directory, shared_status);
}

} // namespace qiqi::dictionary_publish
