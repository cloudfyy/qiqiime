// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/appearance/skindata.h"
#include "common/support/RAII.h"

#include <gsl/gsl>

#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>
#include <string_view>

namespace qiqi {
namespace {

HRESULT ValidateName(
    std::wstring_view name) noexcept {
    if (name.empty() ||
        name.size() > 128 ||
        std::ranges::any_of(
            name,
            [](wchar_t ch) noexcept {
                return ch < L' ';
            })) {
        return kInvalidSkinData;
    }
    if (!::WideCharToMultiByte(
            CP_UTF8,
            WC_ERR_INVALID_CHARS,
            name.data(),
            gsl::narrow_cast<int>(
                name.size()),
            nullptr,
            0,
            nullptr,
            nullptr)) {
        return LastErrorToHResult();
    }
    return S_OK;
}

HRESULT ValidatePalette(
    const SkinPalette&
        palette) noexcept {
    if (std::ranges::any_of(
            palette.colors,
            [](COLORREF value) noexcept {
                return (
                           value &
                           0xff000000u) !=
                       0;
            })) {
        return kInvalidSkinData;
    }
    for (const auto role :
         {SkinColor::CodeText,
          SkinColor::CandidateText,
          SkinColor::SecondaryText,
          SkinColor::EmptyText,
          SkinColor::PageEnabledText,
          SkinColor::PageDisabledText}) {
        if (ColorContrastRatio(
                palette.Get(role),
                palette.Get(
                    SkinColor::Background)) <
            4.5) {
            return kInvalidSkinData;
        }
    }
    if (ColorContrastRatio(
            palette.Get(
                SkinColor::SelectedText),
            palette.Get(
                SkinColor::
                    SelectedBackground)) <
            4.5 ||
        ColorContrastRatio(
            palette.Get(
                SkinColor::MenuHoverText),
            palette.Get(
                SkinColor::
                    MenuHoverBackground)) <
            4.5 ||
        ColorContrastRatio(
            palette.Get(
                SkinColor::SelectedBorder),
            palette.Get(
                SkinColor::Background)) <
            3.0) {
        return kInvalidSkinData;
    }
    return S_OK;
}

} // namespace

bool IsValidImeSkinCatalogId(
    std::wstring_view id) noexcept {
    return !id.empty() &&
        id.size() <= 64 &&
        id.front() >= L'a' &&
        id.front() <= L'z' &&
        std::ranges::all_of(
            id,
            [](wchar_t ch) noexcept {
                return (ch >= L'a' &&
                        ch <= L'z') ||
                    (ch >= L'0' &&
                     ch <= L'9') ||
                    ch == L'-';
            });
}

double ColorContrastRatio(
    COLORREF first,
    COLORREF second) noexcept {
    const auto luminance =
        [](COLORREF color) noexcept {
            const auto linear =
                [](BYTE channel) noexcept {
                    const double value =
                        static_cast<double>(
                            channel) /
                        255.0;
                    return value <= 0.04045
                        ? value / 12.92
                        : std::pow(
                              (value + 0.055) /
                                  1.055,
                              2.4);
                };
            return 0.2126 *
                    linear(GetRValue(
                        color)) +
                0.7152 *
                    linear(GetGValue(
                        color)) +
                0.0722 *
                    linear(GetBValue(
                        color));
        };
    const double first_luminance =
        luminance(first);
    const double second_luminance =
        luminance(second);
    return (std::max(
                first_luminance,
                second_luminance) +
            0.05) /
        (std::min(
             first_luminance,
             second_luminance) +
         0.05);
}

HRESULT ValidateImeSkinCatalog(
    const ImeSkinCatalog&
        catalog) noexcept {
    if (!IsValidImeSkinCatalogId(
            catalog.id) ||
        catalog.skins.size() !=
            kBuiltinImeSkinCount) {
        return kInvalidSkinData;
    }
    std::array<bool, 22> ids{};
    std::array<bool, 22> orders{};
    for (const auto& skin :
         catalog.skins) {
        const auto id =
            gsl::narrow_cast<size_t>(
                std::to_underlying(
                    skin.id));
        if (id == 0 ||
            id >= ids.size() ||
            gsl::at(ids, id) ||
            skin.display_order == 0 ||
            skin.display_order >=
                orders.size() ||
            gsl::at(
                orders,
                skin.display_order)) {
            return kInvalidSkinData;
        }
        gsl::at(ids, id) = true;
        gsl::at(
            orders,
            skin.display_order) =
            true;
        HRESULT result =
            ValidateName(skin.name_zh);
        if (FAILED(result)) {
            return result;
        }
        result =
            ValidateName(skin.name_en);
        if (FAILED(result)) {
            return result;
        }
        result =
            ValidatePalette(
                skin.palettes.light);
        if (FAILED(result)) {
            return result;
        }
        result =
            ValidatePalette(
                skin.palettes.dark);
        if (FAILED(result)) {
            return result;
        }
    }
    return S_OK;
}

} // namespace qiqi
