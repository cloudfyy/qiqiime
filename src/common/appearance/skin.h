// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/appearance/skindata.h"

#include <optional>
#include <span>
#include <string_view>

namespace qiqi {

std::span<const BuiltinImeSkin> GetBuiltinImeSkins() noexcept;
HRESULT MakeBuiltinImeSkinCatalog(ImeSkinCatalog& output) noexcept;
const ImeSkin* FindImeSkin(const ImeSkinCatalog& catalog, ImeSkinId id) noexcept;
std::wstring_view ImeSkinDisplayName(
    const ImeSkinCatalog& catalog, ImeSkinId id, UiLanguage language) noexcept;

HRESULT EnsureConfigAppContainerReadAccess(
    const wchar_t* config_subkey =
        nullptr) noexcept;

// Only desktop initialization/publishing writes. Readers preserve their output on failure.
HRESULT EnsureBuiltinImeSkinCatalog(const wchar_t* config_subkey = nullptr) noexcept;
HRESULT PublishImeSkinCatalog(
    const ImeSkinCatalog& catalog, const wchar_t* config_subkey = nullptr) noexcept;
HRESULT LoadImeSkinCatalog(
    ImeSkinCatalog& output, const wchar_t* config_subkey = nullptr) noexcept;
HRESULT UpdateImeSkinSnapshot(
    ImeSkinId id, std::optional<ImeSkinSnapshot>& snapshot,
    const wchar_t* config_subkey = nullptr) noexcept;
HRESULT UpdateImeSkinSnapshot(
    ImeSkinId id,
    const ImeSkinCatalog& catalog,
    std::optional<ImeSkinSnapshot>& snapshot) noexcept;

} // namespace qiqi
