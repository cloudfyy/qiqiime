// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/sync/changesync.h"
#include "common/support/dicttypes.h"
#include "common/support/dictfiles.h"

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

HRESULT ReadSnapshot(
    Kind kind, const std::filesystem::path& directory, std::vector<uint8_t>& bytes) noexcept;

HRESULT PublishBytes(
    Kind kind, const std::filesystem::path& directory, std::span<const uint8_t> bytes,
    sync::Version& version) noexcept;

} // namespace qiqi::shared_snapshot
