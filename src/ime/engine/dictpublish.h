// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <filesystem>

namespace qiqi {

struct QiQiConfig;
class DictionaryRuntime;
class WubiEngine;

namespace dictionary_publish {

HRESULT UserSyncDirectory(const std::filesystem::path& directory);
HRESULT PrimarySyncDirectory(const std::filesystem::path& directory) noexcept;
void ConfigurePublishers(DictionaryRuntime& runtime) noexcept;
void ConfigurePublishers(WubiEngine& engine) noexcept;
HRESULT ConfigureDataBroker(WubiEngine& engine, bool enabled, bool restricted_app_persistence) noexcept;
void ConfigureDataBroker(DictionaryRuntime& runtime, bool enabled) noexcept;
HRESULT InitializeUserSharing(DictionaryRuntime& runtime);
HRESULT InitializeUserSharing(WubiEngine& engine);
HRESULT PublishConfiguredPrimaryDictionary(
    const QiQiConfig& config,
    const std::filesystem::path& module_directory)
    noexcept;

} // namespace dictionary_publish
} // namespace qiqi
