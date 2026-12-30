// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/platform/fileutil.h"

#include <array>
#include <memory>

namespace qiqi {

inline constexpr std::wstring_view kRuntimeDataPackName = L"qiqiime-data.dat";

enum class RuntimeDataSection : size_t {
    FullCode, Pinyin, Conversion, Charset, Emoji, Symbols, WubiSplit, Count
};

class RuntimeDataPack final {
public:
    HRESULT Open(const std::filesystem::path& path) noexcept;
    std::span<const uint8_t> Section(RuntimeDataSection section) const noexcept;

private:
    struct Slice {
        size_t offset = 0;
        size_t length = 0;
    };

    ReadOnlyFileMapping file_;
    std::array<Slice, static_cast<size_t>(RuntimeDataSection::Count)> directory_{};
};

class RuntimeDataMapping final {
public:
    // An explicit path opens a loose table. Otherwise retain a slice of the shared pack.
    HRESULT Open(const std::filesystem::path* path, RuntimeDataSection section,
        size_t minimum_size, size_t maximum_size) noexcept;
    std::span<const uint8_t> Bytes() const noexcept {
        return pack_ ? slice_ : file_.Bytes();
    }
    std::string_view Text() const noexcept;

private:
    ReadOnlyFileMapping file_;
    std::shared_ptr<const RuntimeDataPack> pack_;
    std::span<const uint8_t> slice_;
};

} // namespace qiqi
