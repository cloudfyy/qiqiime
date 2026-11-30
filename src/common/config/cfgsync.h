// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support/dicttypes.h"

#include <filesystem>

#include <windows.h>

namespace qiqi {

HRESULT
SaveSharedDictionarySyncDirectoryToRegistry(
    SharedDictionaryKind kind,
    const std::filesystem::path&
        directory,
    const wchar_t* subkey = nullptr,
    const GUID* commit_trace_id =
        nullptr,
    const GUID* commit_activity_id =
        nullptr,
    bool* changed = nullptr);

HRESULT
SaveUserDictSyncDirectoryToRegistry(
    const std::filesystem::path&
        directory,
    const wchar_t* subkey = nullptr,
    const GUID* commit_trace_id =
        nullptr,
    const GUID* commit_activity_id =
        nullptr,
    bool* changed = nullptr);

} // namespace qiqi
