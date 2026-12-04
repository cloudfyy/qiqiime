// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/platform/appcontainer.h"
#include "common/config/cfgreg.h"
#include "common/config/cfgschema.h"
#include "common/config/cfgsync.h"
#include "common/platform/datapath.h"
#include "common/support/dicttypes.h"
#include "common/log/trace.h"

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

bool ShouldUseDataBrokerForAuthoritativeWrites()
    noexcept;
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
