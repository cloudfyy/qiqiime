// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgtypes.h"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include <gsl/gsl>

namespace qiqi {

constexpr bool IsValidRestrictedAppPersistenceValue(uint64_t value) noexcept {
    return value <= 1;
}

template <typename T>
struct ConfigField {
    std::string_view backup_key;
    const wchar_t* registry_key;
    T QiQiConfig::* member;
    uint64_t minimum;
    uint64_t maximum;
    bool settings_editable;

    constexpr bool HasSettingsChange(
        const QiQiConfig& baseline,
        const QiQiConfig& current)
        const noexcept {
        return settings_editable &&
            current.*member !=
                baseline.*member;
    }

    constexpr uint64_t Value(
        const QiQiConfig& config)
        const noexcept {
        if constexpr (std::is_enum_v<T>) {
            return gsl::narrow_cast<
                uint64_t>(
                std::to_underlying(
                    config.*member));
        } else {
            return gsl::narrow_cast<
                uint64_t>(
                config.*member);
        }
    }

    constexpr uint64_t RegistryValue(
        const QiQiConfig& config)
        const noexcept {
        if constexpr (
            std::is_same_v<T, size_t>) {
            return std::clamp(
                Value(config),
                minimum,
                maximum);
        } else {
            return Value(config);
        }
    }

    constexpr bool Assign(
        QiQiConfig& config,
        uint64_t value) const noexcept {
        if constexpr (
            std::is_same_v<T, bool>) {
            // Legacy flags accept nonzero; the persistence opt-in requires an explicit 1.
            if (member == &QiQiConfig::restricted_app_persistence &&
                !IsValidRestrictedAppPersistenceValue(value)) return false;
            config.*member = value != 0;
        } else {
            if (value < minimum ||
                value > maximum) {
                return false;
            }
            if constexpr (
                std::is_enum_v<T>) {
                config.*member = T{
                    gsl::narrow_cast<
                        std::underlying_type_t<
                            T>>(value)};
            } else {
                config.*member =
                    gsl::narrow_cast<T>(
                        value);
            }
        }
        return true;
    }
};

inline constexpr ConfigField
    kUiLanguageConfigField{
        "ui_language",
        L"UiLanguage",
        &QiQiConfig::ui_language,
        0,
        2,
        true};

inline constexpr ConfigField kPageSizeConfigField{
    "page_size", L"PageSize", &QiQiConfig::page_size, 1, 9, true};
inline constexpr ConfigField kRestrictedAppPersistenceConfigField{
    "restricted_app_persistence", L"RestrictedAppPersistence", &QiQiConfig::restricted_app_persistence, 0, 1, true};

inline constexpr auto kConfigFields =
    std::tuple{
        ConfigField{
            "primary_dict",
            L"PrimaryDict",
            &QiQiConfig::primary_dict,
            0,
            3,
            true},
        ConfigField{
            "enable_jidian_extra",
            L"EnableJidianExtra",
            &QiQiConfig::
                enable_jidian_extra,
            0,
            1,
            true},
        kPageSizeConfigField,
        ConfigField{
            "candidate_layout",
            L"CandidateLayout",
            &QiQiConfig::
                candidate_layout,
            0,
            1,
            true},
        ConfigField{
            "auto_commit_4code",
            L"AutoCommit4Code",
            &QiQiConfig::
                auto_commit_4code,
            0,
            1,
            true},
        ConfigField{
            "push_commit_5th",
            L"PushCommit5th",
            &QiQiConfig::
                push_commit_5th,
            0,
            1,
            true},
        ConfigField{
            "semicolon_quote_quick_select",
            L"SemicolonQuoteQuickSelect",
            &QiQiConfig::
                semicolon_quote_quick_select,
            0,
            1,
            true},
        ConfigField{
            "show_code_hint",
            L"ShowCodeHint",
            &QiQiConfig::show_code_hint,
            0,
            1,
            true},
        ConfigField{
            "show_pinyin_hint",
            L"ShowPinyinHint",
            &QiQiConfig::show_pinyin_hint,
            0,
            1,
            true},
        ConfigField{
            "enable_z_temp_english",
            L"EnableZTempEnglish",
            &QiQiConfig::
                enable_z_temp_english,
            0,
            1,
            false},
        ConfigField{
            "dynamic_phrase_freq",
            L"DynamicPhraseFreq",
            &QiQiConfig::
                dynamic_phrase_freq,
            0,
            1,
            true},
        ConfigField{
            "default_chinese_mode",
            L"DefaultChineseMode",
            &QiQiConfig::
                default_chinese_mode,
            0,
            1,
            true},
        ConfigField{
            "default_full_width",
            L"DefaultFullWidth",
            &QiQiConfig::
                default_full_width,
            0,
            1,
            false},
        ConfigField{
            "default_chinese_punct",
            L"DefaultChinesePunct",
            &QiQiConfig::
                default_chinese_punct,
            0,
            1,
            false},
        ConfigField{
            "shift_toggle_mode",
            L"ShiftToggleMode",
            &QiQiConfig::
                shift_toggle_mode,
            0,
            1,
            true},
        ConfigField{
            "commit_on_english_switch",
            L"CommitOnEnglishSwitch",
            &QiQiConfig::
                commit_on_english_switch,
            0,
            1,
            true},
        ConfigField{
            "show_status_bar",
            L"ShowStatusBar",
            &QiQiConfig::show_status_bar,
            0,
            1,
            true},
        ConfigField{"enable_emoji", L"EnableEmoji", &QiQiConfig::enable_emoji, 0, 1, true},
        ConfigField{"emoji_hotkey_enabled", L"EmojiHotkeyEnabled", &QiQiConfig::emoji_hotkey_enabled, 0, 1, true},
        ConfigField{
            "beep_on_empty_4code",
            L"BeepOnEmpty4Code",
            &QiQiConfig::
                beep_on_empty_4code,
            0,
            1,
            true},
        ConfigField{
            "beep_on_dup_4code",
            L"BeepOnDup4Code",
            &QiQiConfig::
                beep_on_dup_4code,
            0,
            1,
            true},
        ConfigField{
            "clear_on_empty_4code",
            L"ClearOnEmpty4Code",
            &QiQiConfig::
                clear_on_empty_4code,
            0,
            1,
            true},
        ConfigField{
            "enable_key_sound",
            L"EnableKeySound",
            &QiQiConfig::
                enable_key_sound,
            0,
            1,
            true},
        ConfigField{
            "up_down_page_turn",
            L"UpDownPageTurn",
            &QiQiConfig::
                up_down_page_turn,
            0,
            1,
            true},
        kUiLanguageConfigField,
        ConfigField{
            "underline_style",
            L"UnderlineStyle",
            &QiQiConfig::underline_style,
            0,
            4,
            true},
        ConfigField{
            "bold_underline",
            L"BoldUnderline",
            &QiQiConfig::bold_underline,
            0,
            1,
            true},
        ConfigField{
            "ui_theme",
            L"UiTheme",
            &QiQiConfig::ui_theme,
            0,
            3,
            true},
        ConfigField{
            "ui_text_scale",
            L"UiTextScale",
            &QiQiConfig::ui_text_scale,
            0,
            3,
            true},
        ConfigField{
            "easy_reading",
            L"EasyReading",
            &QiQiConfig::easy_reading,
            0,
            1,
            true},
        ConfigField{
            "enable_code_completion",
            L"EnableCodeCompletion",
            &QiQiConfig::
                enable_code_completion,
            0,
            1,
            true},
        ConfigField{
            "ime_skin_id",
            L"ImeSkinId",
            &QiQiConfig::ime_skin_id,
            0,
            21,
            true},
        ConfigField{
            "candidate_font_size",
            L"CandidateFontSize",
            &QiQiConfig::
                candidate_font_size,
            0,
            72,
            true},
        ConfigField{
            "candidate_font_weight",
            L"CandidateFontWeight",
            &QiQiConfig::
                candidate_font_weight,
            0,
            9,
            true},
        ConfigField{
            "candidate_font_italic",
            L"CandidateFontItalic",
            &QiQiConfig::
                candidate_font_italic,
            0,
            1,
            true},
        ConfigField{
            "space_enter_mode",
            L"SpaceEnterMode",
            &QiQiConfig::space_enter_mode,
            0,
            std::to_underlying(
                WubiSpaceEnterMode::
                    EnterSelectSpaceClear),
            true},
        ConfigField{
            "single_character_mode",
            L"SingleCharacterMode",
            &QiQiConfig::
                single_character_mode,
            0,
            1,
            true},
        ConfigField{
            "full_code_practice",
            L"FullCodePractice",
            &QiQiConfig::
                full_code_practice,
            0,
            1,
            true},
        ConfigField{
            "character_set_filter",
            L"CharacterSetFilter",
            &QiQiConfig::
                character_set_filter,
            std::to_underlying(
                CharacterSetFilter::
                    AllUnicode),
            std::to_underlying(
                CharacterSetFilter::Gbk),
            true},
        ConfigField{
            "phrase_char_selection",
            L"PhraseCharSelection",
            &QiQiConfig::
                phrase_char_selection,
            0,
            1,
            true},
        ConfigField{
            "enable_z_pinyin_lookup",
            L"EnableZPinyinLookup",
            &QiQiConfig::
                enable_z_pinyin_lookup,
            0,
            1,
            true},
        ConfigField{
            "caps_lock_toggle_mode",
            L"CapsLockToggleMode",
            &QiQiConfig::
                caps_lock_toggle_mode,
            0,
            1,
            true},
        ConfigField{
            "output_conversion",
            L"OutputConversion",
            &QiQiConfig::
                output_conversion,
            std::to_underlying(
                OutputConversion::
                    SimplifiedToTraditional),
            std::to_underlying(
                OutputConversion::
                    TraditionalToSimplified),
            true},
        ConfigField{
            "toast_notice_cooldown",
            L"ToastNoticeCooldown",
            &QiQiConfig::
                toast_notice_cooldown,
            std::to_underlying(
                ToastNoticeCooldown::
                    EveryTime),
            std::to_underlying(
                ToastNoticeCooldown::
                    OneDay),
            true},
        kRestrictedAppPersistenceConfigField,
        ConfigField{
            "show_wubi_decomposition",
            L"ShowWubiDecomposition",
            &QiQiConfig::show_wubi_decomposition,
            0,
            1,
            true},
        ConfigField{
            "show_wubi_graphic",
            L"ShowWubiGraphic",
            &QiQiConfig::show_wubi_graphic,
            0,
            1,
            true}
    };

template <typename Visitor>
constexpr void ForEachConfigField(
    Visitor&& visitor)
    noexcept(std::apply(
        [](const auto&... fields) {
            return (
                std::is_nothrow_invocable_v<
                    Visitor&,
                    decltype(fields)> &&
                ...);
        },
        kConfigFields)) {
    std::apply(
        [&visitor](
            const auto&... fields)
        noexcept((
            std::is_nothrow_invocable_v<
                Visitor&,
                decltype(fields)> &&
            ...)) {
            (visitor(fields), ...);
        },
        kConfigFields);
}

struct ConfigStringField {
    std::string_view backup_key;
    const wchar_t* registry_key;
    std::wstring QiQiConfig::* member;
    bool settings_editable;

    constexpr bool HasSettingsChange(
        const QiQiConfig& baseline,
        const QiQiConfig& current)
        const noexcept {
        return settings_editable &&
            current.*member !=
                baseline.*member;
    }
};

inline constexpr auto
    kConfigStringFields = std::tuple{
        ConfigStringField{
            "candidate_font_family",
            L"CandidateFontFamily",
            &QiQiConfig::
                candidate_font_family,
            true}
    };

template <typename Visitor>
constexpr void
ForEachConfigStringField(
    Visitor&& visitor)
    noexcept(std::apply(
        [](const auto&... fields) {
            return (
                std::is_nothrow_invocable_v<
                    Visitor&,
                    decltype(fields)> &&
                ...);
        },
        kConfigStringFields)) {
    std::apply(
        [&visitor](
            const auto&... fields)
        noexcept((
            std::is_nothrow_invocable_v<
                Visitor&,
                decltype(fields)> &&
            ...)) {
            (visitor(fields), ...);
        },
        kConfigStringFields);
}

void MergeSettingsConfig(
    QiQiConfig& external,
    const QiQiConfig& baseline,
    const QiQiConfig& local);

} // namespace qiqi
