// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgtypes.h"
#include "common/platform/runtimedata.h"

#include <string_view>

namespace qiqi {

class CharacterSetIndex final {
public:
    HRESULT Open(const std::filesystem::path& path) noexcept;
    HRESULT OpenBundled() noexcept;
    bool Allows(
        std::wstring_view text,
        CharacterSetFilter filter) const noexcept;

private:
    HRESULT OpenSource(const std::filesystem::path* path) noexcept;
    RuntimeDataMapping mapping_;
};

} // namespace qiqi
