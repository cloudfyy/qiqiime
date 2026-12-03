// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi::test {

class ScopedTemporaryDirectory final {
public:
    explicit ScopedTemporaryDirectory(
        std::string_view stem);
    ~ScopedTemporaryDirectory() noexcept;

    ScopedTemporaryDirectory(
        const ScopedTemporaryDirectory&) = delete;
    ScopedTemporaryDirectory& operator=(
        const ScopedTemporaryDirectory&) =
        delete;
    ScopedTemporaryDirectory(
        ScopedTemporaryDirectory&&) =
        delete;
    ScopedTemporaryDirectory& operator=(
        ScopedTemporaryDirectory&&) =
        delete;

    const std::filesystem::path&
    Path() const noexcept;

private:
    std::filesystem::path path_;
};

std::vector<uint8_t>
ReadFileBytes(
    const std::filesystem::path& path);

std::string
Sha256File(
    const std::filesystem::path& path);

} // namespace qiqi::test
