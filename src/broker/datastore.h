// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/configwire.h"
#include "common/storage/datawire.h"

#include <filesystem>
#include <mutex>
#include <optional>
#include <utility>

namespace qiqi::broker {

class DataStore final {
public:
    DataStore() = default;
    explicit DataStore(
        std::filesystem::path phrase_frequency_path,
        std::filesystem::path user_dictionary_path = {}) noexcept
        : phrase_frequency_path_(std::move(phrase_frequency_path)),
          user_dictionary_path_(std::move(user_dictionary_path)) {
    }
    ~DataStore() = default;

    DataStore(const DataStore&) = delete;
    DataStore& operator=(
        const DataStore&) = delete;
    DataStore(DataStore&&) = delete;
    DataStore& operator=(
        DataStore&&) = delete;

    HRESULT Apply(
        const config::Snapshot&
            snapshot,
        const data::Request& request,
        data::Result& result,
        std::optional<
            std::filesystem::path>&
            user_directory,
        std::optional<
            std::filesystem::path>&
            primary_directory) noexcept;

private:
    std::mutex mutex_;
    std::filesystem::path
        phrase_frequency_path_;
    std::filesystem::path user_dictionary_path_;
};

} // namespace qiqi::broker
