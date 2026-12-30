// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/platform/runtimedata.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace qiqi {

class CandidateQueryBudget;

class PinyinIndex final {
public:
    static constexpr size_t kMaxSyllableLength = 6;

    HRESULT Open(const std::filesystem::path& path) noexcept;
    HRESULT Open(
        const std::filesystem::path& path,
        bool require_tone_marked_readings) noexcept;
    HRESULT OpenBundled() noexcept;
    HRESULT OpenBundled(
        bool require_tone_marked_readings) noexcept;
    bool SupportsToneMarkedReadings() const noexcept {
        return version_ == 2;
    }
    std::vector<std::wstring> Lookup(
        std::wstring_view syllable,
        uint64_t* scanned_entries = nullptr) const;
    std::vector<std::wstring> LookupWithBudget(
        std::wstring_view syllable,
        CandidateQueryBudget& budget,
        size_t candidate_limit) const;
    std::vector<std::wstring> Readings(
        std::wstring_view character) const;

private:
    HRESULT OpenSource(const std::filesystem::path* path, bool require_tone_marked_readings) noexcept;
    RuntimeDataMapping mapping_;
    uint32_t version_ = 0;
    uint32_t forward_count_ = 0;
    uint32_t reading_count_ = 0;
    uint32_t reading_bytes_ = 0;
};

} // namespace qiqi
