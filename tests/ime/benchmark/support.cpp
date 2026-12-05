// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/benchmark/support.h"

#include <stdexcept>

namespace qiqi::test::benchmark {
namespace {

void Require(
    bool condition,
    std::string_view message) {
    if (!condition) {
        throw std::runtime_error(
            std::string(message));
    }
}

} // namespace

QueryFixture::QueryFixture(
    const std::filesystem::path& data,
    bool metrics,
    size_t page_size)
    : data_path_(data) {
    if (metrics) {
        engine_.SetMetricContext(1);
    }
    config_.page_size = page_size;
    config_.primary_dict =
        qiqi::PrimaryDict::Jidian;
    config_.enable_jidian_extra =
        true;
    config_.output_conversion =
        qiqi::OutputConversion::
            TraditionalToSimplified;
    config_.enable_code_completion =
        true;
    Require(
        engine_.ApplyConfig(config_) ==
            S_OK,
        "Could not apply benchmark configuration");
    KeyProcessResult character_set;
    Require(
        engine_.SetCharacterSetFilter(
            config_.character_set_filter,
            character_set,
            data_path_ / L"charset.idx") ==
            S_OK,
        "Could not apply benchmark character-set filter");
    qiqi::KeyProcessResult conversion;
    Require(
        engine_.SetOutputConversion(
            config_.output_conversion,
            conversion,
            data_path_ / L"conv.idx") ==
            S_OK,
        "Could not load benchmark conversion index");
    const auto loaded =
        engine_
            .LoadConfiguredPrimaryDictionaries(
                config_,
                data_path_,
                false);
    Require(
        SUCCEEDED(loaded.hr) &&
            loaded.loaded_count == 2,
        "Could not load benchmark dictionaries");
    Require(
        engine_.SetZPinyinLookup(
            true,
            data_path_ / L"pinyin.idx") ==
            S_OK,
        "Could not load benchmark pinyin index");
}

qiqi::WubiEngine&
QueryFixture::Engine() noexcept {
    return engine_;
}

const std::filesystem::path&
QueryFixture::DataPath()
    const noexcept {
    return data_path_;
}

} // namespace qiqi::test::benchmark
