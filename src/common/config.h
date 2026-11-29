// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/appcontainer.h"
#include "common/cfgreg.h"
#include "common/cfgschema.h"
#include "common/cfgsync.h"
#include "common/datapath.h"
#include "common/dicttypes.h"
#include "common/trace.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include <windows.h>

namespace qiqi {

HRESULT SaveUserDictSyncDirectory(
    const std::filesystem::path& directory,
    const wchar_t* subkey = nullptr);
HRESULT LoadUserDictSyncDirectory(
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
