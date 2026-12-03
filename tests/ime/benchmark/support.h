// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ime/engine/engine.h"

#include <filesystem>

namespace qiqi::test::benchmark {

class QueryFixture final {
public:
    QueryFixture(
        const std::filesystem::path& data,
        bool metrics,
        size_t page_size = 7);

    qiqi::WubiEngine&
    Engine() noexcept;
    const std::filesystem::path&
    DataPath() const noexcept;

private:
    qiqi::WubiEngine engine_;
    qiqi::QiQiConfig config_;
    std::filesystem::path data_path_;
};

} // namespace qiqi::test::benchmark
