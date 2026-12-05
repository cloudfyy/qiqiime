// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include "common/ui/dialog.h"
#include "common/config/config.h"
#include "common/support/RAII.h"
#include "common/ui/settings.h"
#include "common/appearance/skin.h"
#include <string>

namespace qiqi {

struct SkinSelectionState {
    ImeSkinId selected = ImeSkinId::Default;
    bool accepted = false;
    bool done = false;
};

// The state must outlive the returned window.
ScopedWindow CreateSkinSelectionWindow(HINSTANCE instance, HWND parent,
    const ImeSkinCatalog& catalog, DisplayPreferences display, UiLanguage language,
    SkinSelectionState* state, HRESULT* result = nullptr,
    const CandidateFontPreferences& candidate_font = CandidateFontPreferences{}) noexcept;
HRESULT ShowSkinSelectionDialog(HINSTANCE instance, HWND parent,
    const ImeSkinCatalog& catalog, DisplayPreferences display, UiLanguage language, ImeSkinId& selection,
    const CandidateFontPreferences& candidate_font = CandidateFontPreferences{}) noexcept;

// Apply control states from an open settings window to QiQiConfig.
void ReadSettingsFromWindowControls(HWND hwnd, QiQiConfig& config) noexcept;

// Populate an open settings window's controls from QiQiConfig.
void WriteSettingsToWindowControls(HWND hwnd, const QiQiConfig& config) noexcept;
HRESULT WriteSettingsToWindowControlsResult(HWND hwnd, const QiQiConfig& config) noexcept;

// Queue background validation of a custom primary dictionary file path.
// Completion applies the path on the UI thread or preserves the existing selection.
bool SelectCustomPrimaryDictionaryInSettings(
    HWND hwnd, const std::filesystem::path& file_path) noexcept;

// Create a modeless settings window (used by both ShowSettingsDialog and unit tests).
ScopedWindow CreateSettingsWindow(
    HINSTANCE instance, HWND parent, QiQiConfig* bound_config, bool save_on_accept = false) noexcept;

// Returns true on acceptance. With save_on_accept, persistence must succeed before acceptance.
// Failed persistence keeps the window open and does not publish local edits to in_out_config.
// Owns the single-instance mutex; callers must not create it before calling.
bool ShowSettingsDialog(
    HINSTANCE instance, HWND parent, QiQiConfig& in_out_config, bool save_on_accept = false) noexcept;

void ReportSettingsNotificationFailure(
    HWND parent, UiLanguage ui_language, HRESULT result = S_OK) noexcept;

enum class SettingsMessageKind {
    SaveFailure,
    NotificationFailure,
    PrimaryDictionaryPublishFailure,
    DictManagerLaunchFailure,
    InvalidPrimaryDict,
    SaveConflict,
    DraftUnavailable,
    FullCodeUnavailable,
    PinyinUnavailable,
    ConversionUnavailable,
    CharacterSetUnavailable
};

ScopedWindow CreateSettingsMessageWindow(
    HINSTANCE instance, HWND parent, UiLanguage ui_language, SettingsMessageKind kind,
    HRESULT detail_result = S_OK) noexcept;

// Returns a button ID, or zero on creation/modal-loop failure.
int ShowSettingsMessage(
    HWND parent, UiLanguage ui_language, SettingsMessageKind kind,
    HRESULT detail_result = S_OK) noexcept;

std::wstring FormatSettingsMessageText(
    UiLanguage ui_language, SettingsMessageKind kind, HRESULT detail_result = S_OK);

} // namespace qiqi
