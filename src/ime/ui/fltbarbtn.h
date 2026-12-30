// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <ctfutb.h>
#include <msctf.h>
#include <olectl.h>
#include <wrl/client.h>
#include <atomic>
#include <array>
#include <cstdint>
#include <functional>

#include "common/support/comobj.h"
#include "common/config/cfgtypes.h"
#include "common/support/RAII.h"
#include "common/ui/uiutil.h"

namespace qiqi {

using Microsoft::WRL::ComPtr;

inline constexpr COLORREF kImeModeIconGlyphColor = RGB(255, 255, 255);
inline constexpr LONG kImeModeIconFontWeight = FW_SEMIBOLD;
inline constexpr GlyphIconStroke kImeModeIconStroke{
    .width_px = 1,
    .alpha = 128,
    .color = RGB(0, 0, 0)
};

enum class LangBarMenuId : UINT {
    SyncMenuState = 0,
    ToggleChinese = 1,
    ToggleFullWidth = 2,
    TogglePunctuation = 3,
    DictJidian = 4,
    DictHaifeng = 5,
    ToggleExtraDict = 6,
    ToggleStatusBar = 7,
    OpenSettings = 8,
    ToggleUiLanguage = 10,
    OpenAbout = 11,
    OpenHelp = 12,
    OpenEmoji = 13
};

struct LangBarState {
    bool chinese_mode = true;
    bool full_width = false;
    bool chinese_punct = true;
    bool show_status_bar = false;
    bool show_emoji = false;
    bool emoji_hotkey_registered = false;
    PrimaryDict primary_dict = PrimaryDict::Jidian;
    bool enable_jidian_extra = true;
    UiLanguage ui_language = UiLanguage::Auto;
    bool ui_language_read_only = false;
    DisplayPreferences display{};
    std::optional<ImeSkinSnapshot> skin_snapshot;
};

struct LangBarMenuItem {
    LangBarMenuId id{};
    const wchar_t* text = nullptr;
    bool checked = false;
    bool enabled = true;

    constexpr bool IsSeparator() const noexcept { return text == nullptr; }
};

struct NativeMenuTarget {
    HWND owner = nullptr;
    HWND theme_window = nullptr;
    uint64_t log_id = 0;
    HRESULT result = S_OK;
    // MMC requests arrive in physical screen coordinates.
    bool follow_owner_monitor = false;
};

// Returning false after SyncMenuState cancels opening the menu.
using ContextMenuAction = std::function<bool(LangBarMenuId)>;
using NativeMenuTargetResolver = std::function<NativeMenuTarget()>;

HRESULT ShowImeContextMenu(const LangBarState& state, POINT screen_pt, bool align_bottom,
    const ContextMenuAction& dispatch, const NativeMenuTargetResolver& native_target = {});

struct MmcPopupOwners {
    HWND toolbar = nullptr;
    HWND menu = nullptr;
    bool has_context_root = false;
};

MmcPopupOwners ResolveMmcPopupOwners(HWND context, HWND active, HWND foreground) noexcept;
HWND ResolveMmcConsoleRoot(HWND window) noexcept;

// Implements ITfLangBarItemButton + ITfSource registered with GUID_LBI_INPUTMODE
// to render the Windows taskbar tray "中/英" icon and right-click context menu.
class LangBarButton final
    : public ComObjectBase<LangBarButton, ITfLangBarItemButton, ITfSource> {
public:
    using ActionCallback = std::function<void(LangBarMenuId action_id)>;
    using MenuOwnerCallback = std::function<HWND()>;
    using MenuItems = std::array<LangBarMenuItem, 9>;
    enum class PopupMode { Themed, Native };

    explicit LangBarButton(
        ActionCallback callback = {},
        MenuOwnerCallback menu_owner_callback = {},
        PopupMode popup_mode = PopupMode::Themed) noexcept;
    ~LangBarButton() noexcept;

    LangBarButton(const LangBarButton&) = delete;
#pragma warning(suppress : 26456) // The base assignment operators are also deleted.
    LangBarButton& operator=(const LangBarButton&) = delete;
    LangBarButton(LangBarButton&&) = delete;
#pragma warning(suppress : 26456)
    LangBarButton& operator=(LangBarButton&&) = delete;

    bool QueryAdditionalInterfaces(REFIID riid, void** ppvObj) noexcept {
        return MatchBaseInterfaces<ITfLangBarItemButton, ITfLangBarItem>(riid, ppvObj);
    }

    // ITfLangBarItem
    STDMETHODIMP GetInfo(TF_LANGBARITEMINFO* pInfo) noexcept override;
    STDMETHODIMP GetStatus(DWORD* pdwStatus) noexcept override;
    STDMETHODIMP Show(BOOL fShow) noexcept override;
    STDMETHODIMP GetTooltipString(BSTR* pbstrToolTip) noexcept override;

    // ITfLangBarItemButton
    STDMETHODIMP OnClick(TfLBIClick click, POINT pt, const RECT* prcArea) override;
    STDMETHODIMP InitMenu(ITfMenu* pMenu) override;
    STDMETHODIMP OnMenuSelect(UINT wID) override;
    STDMETHODIMP GetIcon(HICON* phIcon) noexcept override;
    STDMETHODIMP GetText(BSTR* pbstrText) noexcept override;

    // ITfSource
    STDMETHODIMP AdviseSink(REFIID riid, IUnknown* punk, DWORD* pdwCookie) override;
    STDMETHODIMP UnadviseSink(DWORD dwCookie) noexcept override;

    void UpdateState(const LangBarState& state) noexcept;
    void Disconnect() noexcept;
    HRESULT ShowContextMenu(POINT screen_pt, bool align_bottom);
    const LangBarState& State() const noexcept { return state_; }
    uint64_t LogId() const noexcept { return log_id_; }
    void ForceAppContainerForTest(
        bool enabled) noexcept {
        force_app_container_for_test_ =
            enabled;
    }

    static MenuItems BuildSharedMenuItems(const LangBarState& state) noexcept;
    // The returned menu must be destroyed before out_bg_brush.
    static ScopedMenu BuildSharedPopupMenu(
        const LangBarState& state,
        HWND owner_hwnd,
        ScopedGdiHandle<HBRUSH>&
            out_bg_brush) noexcept;
    static void ShowSharedPopupMenu(
        const LangBarState& state, POINT screen_pt, const ActionCallback& callback, bool align_bottom = false);

    static constexpr bool KeepsMenuOpen(LangBarMenuId id) noexcept {
        switch (id) {
            case LangBarMenuId::ToggleChinese:
            case LangBarMenuId::ToggleFullWidth:
            case LangBarMenuId::TogglePunctuation:
            case LangBarMenuId::DictJidian:
            case LangBarMenuId::DictHaifeng:
            case LangBarMenuId::ToggleExtraDict:
            case LangBarMenuId::ToggleStatusBar:
            case LangBarMenuId::ToggleUiLanguage:
                return true;
            default:
                return false;
        }
    }

private:
    static ScopedIcon CreateTextIcon(wchar_t ch) noexcept;
    HRESULT StartThemeNotifications() noexcept;
    void StopThemeNotifications() noexcept;
    static LRESULT CALLBACK ThemeWndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) noexcept;
    HRESULT NotifyUpdate(DWORD flags) noexcept;
    bool UsesTsfOwnedMenu() const noexcept;
    NativeMenuTarget ResolveNativeMenuTarget();

    const uint64_t log_id_;
    const PopupMode popup_mode_;
    ComPtr<ITfLangBarItemSink> sink_;
    DWORD sink_cookie_ = 0;
    bool visible_ = true;
    ScopedWindow theme_window_;
    bool theme_update_pending_ = false;
    bool force_app_container_for_test_ =
        false;
    LangBarState state_{};
    ActionCallback action_callback_;
    MenuOwnerCallback menu_owner_callback_;
};

} // namespace qiqi
