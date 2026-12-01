// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/engine/dictpublish.h"

#include "common/config/config.h"
#include "common/platform/appcontainer.h"
#include "ime/engine/dictruntime.h"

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

HRESULT InitializeUserSharing(DictionaryRuntime& runtime) {
    std::filesystem::path shared_directory;
    HRESULT shared_status = S_OK;
    if (IsProcessAppContainer()) {
        shared_status = LoadUserDictSyncDirectory(shared_directory);
    }
    return runtime.InitializeUserDictionarySharing(shared_directory, shared_status);
}

} // namespace qiqi::dictionary_publish
