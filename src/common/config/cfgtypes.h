// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include <gsl/gsl>

namespace qiqi {

inline constexpr HRESULT kRestrictedAppPersistenceDisabled = HRESULT_FROM_WIN32(ERROR_ACCESS_DISABLED_BY_POLICY);

enum class PrimaryDict {
    Jidian,
    Haifeng,
    BuiltinOnly,
    Custom
};

enum class UiLanguage {
    Auto,
    ZhCn,
    EnUs
};

enum class ToastNoticeCooldown : uint8_t {
    EveryTime = 0,
    FiveMinutes = 1,
    OneHour = 2,
    OneDay = 3
};

enum class CompositionUnderlineStyle {
    Dot,
    Solid,
    Dash,
    Squiggle,
    None
};

enum class CandidateLayout {
    Horizontal,
    Vertical
};

enum class WubiSpaceEnterMode : uint8_t {
    SpaceSelectEnterCode = 0,
    SpaceSelectEnterClear = 1,
    EnterSelectSpaceClear = 2
};

enum class OutputConversion : uint8_t {
    Off = 0,
    SimplifiedToTraditional = 1,
    TraditionalToSimplified = 2
};

enum class CharacterSetFilter : uint8_t {
    AllUnicode = 0,
    Gb2312 = 1,
    Gbk = 2
};

enum class UiTheme {
    System,
    Light,
    Dark,
    HighContrast
};

enum class UiTextScale {
    Percent100,
    Percent125,
    Percent150,
    Percent200
};

enum class CandidateFontWeight {
    Auto,
    Thin,
    ExtraLight,
    Light,
    Normal,
    Medium,
    SemiBold,
    Bold,
    ExtraBold,
    Black
};

enum class ImeSkinId : uint32_t {
    Default,
    Firefly,
    Inkstone,
    JadePool,
    StarryAbyss,
    AutumnBrocade,
    BambooDew,
    IvoryPaper,
    ObsidianNight,
    IcySilk,
    InkSeal,
    TerracottaDusk,
    SmokyMist,
    SilverFrost,
    SunsetClouds,
    VioletPath,
    TeaMist,
    AzureTides,
    ThawingSnow,
    SpringShore,
    PeachBlossom,
    EmeraldHaze,
    Invalid = UINT32_MAX
};

inline constexpr std::array<
    std::string_view, 22> kImeSkinIds{
    "default",
    "firefly",
    "inkstone",
    "jade-pool",
    "starry-abyss",
    "autumn-brocade",
    "bamboo-dew",
    "ivory-paper",
    "obsidian-night",
    "icy-silk",
    "ink-seal",
    "terracotta-dusk",
    "smoky-mist",
    "silver-frost",
    "sunset-clouds",
    "violet-path",
    "tea-mist",
    "azure-tides",
    "thawing-snow",
    "spring-shore",
    "peach-blossom",
    "emerald-haze"
};

constexpr std::string_view
ImeSkinIdToString(ImeSkinId id) noexcept {
    const auto index =
        std::to_underlying(id);
    return index < kImeSkinIds.size()
        ? gsl::at(kImeSkinIds, index)
        : std::string_view{};
}

template <typename Character>
constexpr std::optional<ImeSkinId>
ParseImeSkinId(
    std::basic_string_view<Character>
        text) noexcept {
    for (const auto indexed_id :
         std::views::enumerate(
             kImeSkinIds)) {
        const auto index =
            std::get<0>(indexed_id);
        const std::string_view id =
            std::get<1>(indexed_id);
        if (std::ranges::equal(
                text, id)) {
            return ImeSkinId{
                gsl::narrow_cast<
                    std::underlying_type_t<
                        ImeSkinId>>(
                    index)};
        }
    }
    return std::nullopt;
}

struct DisplayPreferences {
    UiTheme theme = UiTheme::System;
    UiTextScale text_scale =
        UiTextScale::Percent100;
    bool easy_reading = false;

    bool operator==(
        const DisplayPreferences&)
        const noexcept = default;
};

constexpr int TextScalePercent(
    UiTextScale scale) noexcept {
    switch (scale) {
    case UiTextScale::Percent125:
        return 125;
    case UiTextScale::Percent150:
        return 150;
    case UiTextScale::Percent200:
        return 200;
    default:
        return 100;
    }
}

constexpr LONG CandidateFontWeightToGdi(
    CandidateFontWeight weight) noexcept {
    switch (weight) {
    case CandidateFontWeight::Thin:
        return FW_THIN;
    case CandidateFontWeight::ExtraLight:
        return FW_EXTRALIGHT;
    case CandidateFontWeight::Light:
        return FW_LIGHT;
    case CandidateFontWeight::Normal:
        return FW_NORMAL;
    case CandidateFontWeight::Medium:
        return FW_MEDIUM;
    case CandidateFontWeight::SemiBold:
        return FW_SEMIBOLD;
    case CandidateFontWeight::Bold:
        return FW_BOLD;
    case CandidateFontWeight::ExtraBold:
        return FW_EXTRABOLD;
    case CandidateFontWeight::Black:
        return FW_HEAVY;
    case CandidateFontWeight::Auto:
    default:
        return FW_NORMAL;
    }
}

constexpr CandidateFontWeight
CandidateFontWeightFromGdi(
    LONG weight) noexcept {
    if (weight <= 0) {
        return CandidateFontWeight::Auto;
    }
    const LONG rounded =
        std::clamp<LONG>(
            (weight + 50) / 100,
            1,
            9);
    switch (rounded) {
    case 1:
        return CandidateFontWeight::Thin;
    case 2:
        return CandidateFontWeight::
            ExtraLight;
    case 3:
        return CandidateFontWeight::Light;
    case 4:
        return CandidateFontWeight::Normal;
    case 5:
        return CandidateFontWeight::Medium;
    case 6:
        return CandidateFontWeight::
            SemiBold;
    case 7:
        return CandidateFontWeight::Bold;
    case 8:
        return CandidateFontWeight::
            ExtraBold;
    case 9:
        return CandidateFontWeight::Black;
    default:
        return CandidateFontWeight::Auto;
    }
}

struct CandidateFontPreferences {
    std::wstring family;
    size_t point_size = 0;
    CandidateFontWeight weight =
        CandidateFontWeight::Auto;
    bool italic = false;

    bool operator==(
        const CandidateFontPreferences&)
        const noexcept = default;
};

struct QiQiConfig {
    PrimaryDict primary_dict =
        PrimaryDict::Jidian;
    bool enable_jidian_extra = true;
    std::wstring primary_dict_path;
    std::wstring user_dict_path;
    size_t page_size = 5;
    CandidateLayout candidate_layout =
        CandidateLayout::Horizontal;
    bool auto_commit_4code = true;
    bool push_commit_5th = true;
    bool semicolon_quote_quick_select =
        true;
    bool show_code_hint = true;
    bool show_pinyin_hint = false;
    bool show_wubi_decomposition = false;
    bool show_wubi_graphic = false;
    bool enable_code_completion = true;
    bool single_character_mode = false;
    bool full_code_practice = false;
    CharacterSetFilter character_set_filter =
        CharacterSetFilter::AllUnicode;
    bool phrase_char_selection = false;
    bool enable_z_temp_english = true;
    bool enable_z_pinyin_lookup = false;
    bool dynamic_phrase_freq = false;
    bool default_chinese_mode = true;
    bool default_full_width = false;
    bool default_chinese_punct = true;
    bool shift_toggle_mode = true;
    bool caps_lock_toggle_mode = false;
    // Keep the persisted key for compatibility; it also applies when leaving the IME.
    bool commit_on_english_switch = true;
    bool show_status_bar = false;
    bool enable_emoji = true;
    bool emoji_hotkey_enabled = false;
    bool beep_on_empty_4code = true;
    bool beep_on_dup_4code = false;
    bool clear_on_empty_4code = false;
    bool enable_key_sound = false;
    bool up_down_page_turn = false;
    WubiSpaceEnterMode space_enter_mode =
        WubiSpaceEnterMode::
            SpaceSelectEnterCode;
    OutputConversion output_conversion =
        OutputConversion::
            TraditionalToSimplified;
    ToastNoticeCooldown toast_notice_cooldown =
        ToastNoticeCooldown::OneDay;
    UiLanguage ui_language =
        UiLanguage::Auto;
    CompositionUnderlineStyle
        underline_style =
            CompositionUnderlineStyle::
                Dot;
    bool bold_underline = false;
    UiTheme ui_theme = UiTheme::System;
    UiTextScale ui_text_scale =
        UiTextScale::Percent100;
    bool easy_reading = false;
    bool restricted_app_persistence = false;
    ImeSkinId ime_skin_id =
        ImeSkinId::Default;
    std::wstring candidate_font_family;
    size_t candidate_font_size = 0;
    CandidateFontWeight
        candidate_font_weight =
            CandidateFontWeight::Auto;
    bool candidate_font_italic = false;

    bool operator==(
        const QiQiConfig&)
        const noexcept = default;
};

constexpr DisplayPreferences
GetDisplayPreferences(
    const QiQiConfig& config) noexcept {
    return {
        config.ui_theme,
        config.ui_text_scale,
        config.easy_reading};
}

inline CandidateFontPreferences
GetCandidateFontPreferences(
    const QiQiConfig& config) {
    return {
        config.candidate_font_family,
        config.candidate_font_size,
        config.candidate_font_weight,
        config.candidate_font_italic};
}

constexpr bool
IsValidCandidateFontFamily(
    std::wstring_view family) noexcept {
    return family.size() <
            LF_FACESIZE &&
        family.find(L'\0') ==
            std::wstring_view::npos;
}

constexpr std::string_view
PrimaryDictToString(
    PrimaryDict dict) noexcept {
    switch (dict) {
    case PrimaryDict::Haifeng:
        return "haifeng";
    case PrimaryDict::BuiltinOnly:
        return "builtin";
    case PrimaryDict::Custom:
        return "custom";
    case PrimaryDict::Jidian:
    default:
        return "jidian";
    }
}

inline constexpr std::array<
    std::wstring_view, 3>
    kBundledDictFileNames = {
        L"wubi86_jidian.txt",
        L"wubi86_jidian_extra.txt",
        L"wubi86_haifeng.txt"
    };

enum class DictionarySourceRole {
    Primary,
    Extra
};

struct DictionarySource {
    DictionarySourceRole role;
    std::wstring_view file_name;
};

inline constexpr std::array<
    DictionarySource, 3>
    kBundledDictionarySources{{
        {
            DictionarySourceRole::
                Primary,
            std::get<0>(
                kBundledDictFileNames)
        },
        {
            DictionarySourceRole::Extra,
            std::get<1>(
                kBundledDictFileNames)
        },
        {
            DictionarySourceRole::
                Primary,
            std::get<2>(
                kBundledDictFileNames)
        }
    }};

constexpr std::span<
    const DictionarySource>
GetBundledDictionaryLoadPlan(
    PrimaryDict primary,
    bool enable_extra) noexcept {
    const std::span<
        const DictionarySource>
        sources(kBundledDictionarySources);
    switch (primary) {
    case PrimaryDict::Jidian:
        return sources.first(
            enable_extra ? 2 : 1);
    case PrimaryDict::Haifeng:
        return sources.subspan(2, 1);
    case PrimaryDict::BuiltinOnly:
    case PrimaryDict::Custom:
    default:
        return {};
    }
}

constexpr const wchar_t*
ResolveDictionaryPathDisplayText(
    const std::wstring& configured_path,
    const wchar_t* empty_placeholder)
    noexcept {
    return configured_path.empty()
        ? empty_placeholder
        : configured_path.c_str();
}

} // namespace qiqi
