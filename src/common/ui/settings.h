// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgtypes.h"

#include <windows.h>

namespace qiqi {

enum class SettingsToastKind {
    SaveFailure,
    NotificationFailure,
    LaunchFailure,
    FullCodeUnavailable,
    PinyinUnavailable,
    ConversionUnavailable,
    CharacterSetUnavailable,
    ReadOnlyEnvironment,
    BuiltinEnvironment,
    DictionaryWriteFailure,
    UserDictionaryUnavailable,
    DictionarySyncFailure,
    PrimaryDictionaryRetained,
    PrimaryDictionaryFallback,
    PrimaryDictionaryUnavailable,
    ExtraDictionaryUnavailable,
    PrimaryDictionaryPublishFailure,
    ConfigRefreshFailure,
    AddUserWordFailure,
    DictionaryEditFailure,
    EmojiLoading,
    EmojiUnavailable,
    EmojiHotkeyUnavailable,
};

using SettingsLauncherForTest =
    HRESULT (*)(HINSTANCE module, HWND owner) noexcept;

bool ActivateExistingSettingsWindow() noexcept;
HRESULT OpenStandaloneSettings(
    HINSTANCE module, HWND owner, UiLanguage language) noexcept;
void SetSettingsLauncherForTest(
    SettingsLauncherForTest launcher) noexcept;

void ShowSettingsToast(
    UiLanguage language, SettingsToastKind kind) noexcept;
void UpdateSettingsToastLanguage(UiLanguage language) noexcept;
ToastNoticeCooldown SetSettingsToastCooldown(
    ToastNoticeCooldown cooldown) noexcept;
using SettingsToastClockForTest =
    ULONGLONG (*)() noexcept;
SettingsToastClockForTest
SetSettingsToastClockForTest(
    SettingsToastClockForTest clock) noexcept;
void ResetSettingsToastCooldownForTest() noexcept;

} // namespace qiqi
