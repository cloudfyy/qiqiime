// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <msctf.h>
#include <atomic>

namespace qiqi {

// Global DLL instance and active COM object counter for DllCanUnloadNow
extern HINSTANCE g_dll_instance;
extern std::atomic<long> g_com_object_count;

// Shared Win32 window class names (unregistered on dynamic DLL unload)
inline constexpr const wchar_t* kCandidateWndClass = L"QiQiIMECandidatePopupClass";
inline constexpr const wchar_t* kEmojiTooltipWndClass = L"QiQiIMEEmojiTooltipClass";
inline constexpr const wchar_t* kStatusBarWndClass = L"QiQiIMEStatusBarPopupClass";
inline constexpr const wchar_t* kStatusBarTooltipWndClass = L"QiQiIMEStatusBarTooltipClass";
inline constexpr const wchar_t* kLangBarThemeWndClass = L"QiQiIMELangBarThemeClass";
inline constexpr const wchar_t* kSettingsWndClass = L"QiQiIMESettingsDialogClass";
inline constexpr const wchar_t* kInfoWndClass = L"QiQiIMEInfoDialogClass";
inline constexpr const wchar_t* kSettingsMessageWndClass = L"QiQiIMESettingsMessageClass";
inline constexpr const wchar_t* kSettingsToastWndClass = L"QiQiIMESettingsToastClass";
inline constexpr const wchar_t* kNativeToastAppUserModelId = L"QiQiIME.InputMethod";
inline constexpr GUID kNativeToastProtocolActivator = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x12, 0x09, 0x00, 0x01}
};
inline constexpr const wchar_t* kConfigAsyncWndClass = L"QiQiIMEConfigAsyncClass";
inline constexpr UINT kSettingsLanguageChangedMessage = WM_APP + 0x100;
inline constexpr UINT kSettingsExternalConfigChangedMessage = WM_APP + 0x101;
inline constexpr UINT kSettingsConfigLoadedMessage = WM_APP + 0x103;
inline constexpr UINT kToolAsyncOperationMessage = WM_APP + 0x104;
inline constexpr UINT kPrimaryDictionaryPublishRequestMessage =
    WM_APP + 0x105;
inline constexpr UINT kPrimaryDictionaryPublishResultMessage =
    WM_APP + 0x106;
inline constexpr UINT kDictionaryFailureMessage =
    WM_APP + 0x107;
inline constexpr UINT kQuickSettingsSaveResultMessage = WM_APP + 0x108;
inline constexpr UINT kConfigAsyncRefreshRequestMessage =
    WM_APP + 0x102;
inline constexpr const wchar_t* kSettingsSingleInstanceMutexName = L"Local\\QiQiIMESettingsSingleInstanceMutex";
inline constexpr const wchar_t* kMenuWndClass = L"QiQiIMEQuickSettingsMenuClass";
inline constexpr const wchar_t* kGitHubRepoUrl = L"https://github.com/cloudfyy/qiqiime";

// {8E7B9D31-5A42-4C81-9F11-202610290001}
inline constexpr CLSID kClsidQiQiTextService = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x01}
};

// {8E7B9D31-5A42-4C81-9F11-202610290002}
inline constexpr GUID kGuidProfileWubi86 = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x02}
};

// {8E7B9D31-5A42-4C81-9F11-202610290003}
inline constexpr GUID kGuidCandidateUIElement = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x03}
};

// {E6D1BD11-82F7-4903-AE21-1A6397CDE2EB}, Windows Search candidate integration.
inline constexpr GUID kGuidIntegrationStyleSearchbox = {
    0xe6d1bd11, 0x82f7, 0x4903, {0xae, 0x21, 0x1a, 0x63, 0x97, 0xcd, 0xe2, 0xeb}
};

// {8E7B9D31-5A42-4C81-9F11-202610290004}
inline constexpr GUID kGuidPreservedKeyToggleMode = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x04}
};

// {8E7B9D31-5A42-4C81-9F11-202610290005}
inline constexpr GUID kGuidPreservedKeyToggleFullWidth = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x05}
};

// {8E7B9D31-5A42-4C81-9F11-202610290006}
inline constexpr GUID kGuidPreservedKeyTogglePunctuation = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x06}
};

// {8E7B9D31-5A42-4C81-9F11-202610290007}
inline constexpr GUID kGuidDisplayAttributeInput = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x07}
};

// {8E7B9D31-5A42-4C81-9F11-202610290008}
inline constexpr GUID kGuidPreservedKeyAddUserWord = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x08}
};

inline constexpr GUID kGuidPreservedKeyOpenEmoji = {
    0xc7b2f817, 0x2c71, 0x48d9, {0x9b, 0x70, 0x74, 0x83, 0x36, 0x46, 0x28, 0x57}
};

// {8E7B9D31-5A42-4C81-9F11-202610290009}
// TSF Global Compartment GUID used as a zero-latency cross-process notification bus for config/dictionary updates
inline constexpr GUID kGuidCompartmentConfigVersion = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x09}
};

// {8E7B9D31-5A42-4C81-9F11-20261029000A}
// TSF Global Compartment GUID storing the packed (short x, short y) screen position of StatusBarUI across processes
inline constexpr GUID kGuidCompartmentStatusBarPos = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x0a}
};

// {8E7B9D31-5A42-4C81-9F11-20261029000B}
// Cross-process change_sync Source GUID for user dictionary channels
inline constexpr GUID kGuidSyncSourceDictionary = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x0b}
};

// {8E7B9D31-5A42-4C81-9F11-20261029000C}
// Cross-process change_sync Source GUID for phrase frequency channels
inline constexpr GUID kGuidSyncSourcePhraseFrequency = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x0c}
};

// {8E7B9D31-5A42-4C81-9F11-20261029000D}
// Cross-process change_sync Source GUID for replacement system primary dictionary channels.
inline constexpr GUID kGuidSyncSourcePrimaryDictionary = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x0d}
};

// {8E7B9D31-5A42-4C81-9F11-20261029000D}
// COM CLSID for the out-of-process configuration broker.
inline constexpr CLSID kClsidQiQiConfigBroker = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x0d}
};

// {8E7B9D31-5A42-4C81-9F11-20261029000E}
inline constexpr GUID kAppIdQiQiConfigBroker = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x0e}
};

inline constexpr CLSID kClsidQiQiConfigReader = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x0f}
};

inline constexpr GUID kAppIdQiQiConfigReader = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x10}
};

inline constexpr GUID kGuidConfigBrokerEtwProvider = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x11}
};

inline constexpr GUID kGuidBrokerLauncherEtwProvider = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x12}
};

// {EA046D79-3E67-4BE5-8300-6B09930E7F06}
inline constexpr GUID kGuidWubiAnnotatorEtwProvider = {
    0xea046d79, 0x3e67, 0x4be5, {0x83, 0x00, 0x6b, 0x09, 0x93, 0x0e, 0x7f, 0x06}
};

// {8E7B9D31-5A42-4C81-9F11-202610290020}
inline constexpr GUID kIIDQiQiConfigBroker = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x20}
};

// {8E7B9D31-5A42-4C81-9F11-202610290021}
inline constexpr GUID kIIDAsyncQiQiConfigBroker = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x21}
};

// {8E7B9D31-5A42-4C81-9F11-202610290022}
inline constexpr GUID kIIDQiQiDataBroker = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x22}
};

inline constexpr GUID kIIDQiQiWriteRelay = {
    0x8e7b9d31, 0x5a42, 0x4c81, {0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x23}
};

inline constexpr LANGID kChineseSimplifiedLangId = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
inline constexpr const wchar_t* kTextServiceDesc = L"奇奇五笔 (QiQi Wubi)";
inline constexpr const wchar_t* kProfileDescZh = L"奇奇五笔";
inline constexpr const wchar_t* kProfileDescEn = L"QiQi Wubi";
inline constexpr const wchar_t* kProfileDesc = kProfileDescZh;

} // namespace qiqi
