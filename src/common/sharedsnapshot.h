// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/changesync.h"
#include "common/config.h"
#include "common/dictfiles.h"

#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace qiqi::shared_snapshot {

using Kind = SharedDictionaryKind;

constexpr bool Incremental(Kind kind) noexcept {
    return kind == Kind::UserDictionary;
}

std::filesystem::path DefaultDirectory(Kind kind);
std::filesystem::path SnapshotPath(Kind kind, const std::filesystem::path& directory);
sync::Source Source(Kind kind) noexcept;

HRESULT SaveDirectoryToRegistry(
    Kind kind, const std::filesystem::path& directory, const wchar_t* subkey = nullptr,
    const GUID* commit_trace_id = nullptr, const GUID* broker_activity_id = nullptr,
    bool* changed = nullptr);
HRESULT LoadDirectoryFromRegistry(
    Kind kind, std::filesystem::path& directory, const wchar_t* subkey = nullptr);
HRESULT PublishDirectory(
    Kind kind, const std::filesystem::path& directory, const wchar_t* subkey = nullptr,
    bool wait_for_completion = false) noexcept;
HRESULT ReadSnapshot(
    Kind kind, const std::filesystem::path& directory, std::vector<uint8_t>& bytes) noexcept;

HRESULT PublishBytes(
    Kind kind, const std::filesystem::path& directory, std::span<const uint8_t> bytes,
    sync::Version& version) noexcept;

} // namespace qiqi::shared_snapshot
