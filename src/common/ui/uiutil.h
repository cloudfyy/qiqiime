// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <commctrl.h>
#include <gsl/gsl>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include "common/support/RAII.h"
#include "common/support/i18n.h"
#include "common/log/logger.h"
#include "common/ui/dpi.h"
#include "common/ui/controls.h"

namespace qiqi {

inline constexpr int kSmallBrandIconSize = 16;
inline constexpr int kLargeBrandIconSize = 48;

template <typename ControlId>
    requires std::is_enum_v<ControlId>
[[nodiscard]] HWND GetChildControl(HWND parent, ControlId id) noexcept {
    return ::GetDlgItem(parent, std::to_underlying(id));
}

struct WindowDcGuardTraits {
    using ContextType  = HWND;
    using ResourceType = HDC;
    static constexpr HDC Invalid() noexcept { return nullptr; }
    static constexpr bool IsValid(const ResourceType& hdc) noexcept { return hdc != nullptr; }
    static HDC Acquire(HWND hwnd) noexcept {
        const HDC dc = ::GetDC(hwnd);
        if (!dc) {
            QIQI_LOG_DEBUG("ScopedWindowDC::GetDC failed");
        }
        return dc;
    }
    static void Release(HWND hwnd, HDC hdc) noexcept { ::ReleaseDC(hwnd, hdc); }
};

struct SaveDcGuardTraits {
    using ContextType  = HDC;
    using ResourceType = int;
    static constexpr int Invalid() noexcept { return 0; }
    static constexpr bool IsValid(int saved) noexcept { return saved != 0; }
    static int Acquire(HDC hdc) noexcept { return hdc ? ::SaveDC(hdc) : 0; }
    static void Release(HDC hdc, int saved) noexcept { ::RestoreDC(hdc, saved); }
};

struct SelectObjectGuardTraits {
    using ContextType  = HDC;
    using ResourceType = HGDIOBJ;
    static constexpr HGDIOBJ Invalid() noexcept { return nullptr; }
    static bool IsValid(HGDIOBJ obj) noexcept { return obj != nullptr && obj != HGDI_ERROR; }
    static HGDIOBJ Acquire(HDC hdc, HGDIOBJ new_obj) noexcept {
        return (hdc && new_obj) ? ::SelectObject(hdc, new_obj) : nullptr;
    }
    static void Release(HDC hdc, HGDIOBJ old_obj) noexcept { ::SelectObject(hdc, old_obj); }
};

using ScopedWindowDC     = ScopedContextGuard<WindowDcGuardTraits>;
using ScopedSaveDC       = ScopedContextGuard<SaveDcGuardTraits>;
using ScopedSelectObject = ScopedContextGuard<SelectObjectGuardTraits>;

inline bool GetListViewItemBounds(HWND list, int index, RECT& bounds) noexcept {
    bounds.left = LVIR_BOUNDS;
    return ::SendMessageW(list, LVM_GETITEMRECT, gsl::narrow_cast<WPARAM>(index),
        reinterpret_cast<LPARAM>(&bounds)) != FALSE;
}

inline HRESULT InsertListViewColumns(
    HWND list, std::span<const wchar_t* const> labels, std::span<const int> widths, UINT dpi,
    UiTextScale scale = UiTextScale::Percent100) {
    if (!::IsWindow(list)) return HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
    std::array<wchar_t, 64> name{};
    if (!::GetClassNameW(list, name.data(), gsl::narrow_cast<int>(name.size()))) {
        const DWORD error = ::GetLastError();
        return Win32ErrorToHResult(error);
    }
    if (std::wcscmp(name.data(), WC_LISTVIEWW) != 0) return E_INVALIDARG;
    if (labels.size() != widths.size() ||
        labels.size() > gsl::narrow_cast<size_t>((std::numeric_limits<int>::max)())) return E_INVALIDARG;
    for (size_t i = 0; i < labels.size(); ++i) {
        if (!gsl::at(labels, i) || gsl::at(widths, i) < 0) return E_INVALIDARG;
    }
    for (size_t i = 0; i < labels.size(); ++i) {
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH;
        std::wstring text(gsl::at(labels, i));
        column.pszText = text.data();
        column.cx = ScaleDisplayPx(gsl::at(widths, i), dpi, scale);
        if (ListView_InsertColumn(list, gsl::narrow_cast<int>(i), &column) < 0) return E_FAIL;
    }
    return S_OK;
}

inline HRESULT InsertListViewColumns(
    HWND list, std::span<const wchar_t* const> labels, std::span<const int> widths,
    const FluentD2DThemeContext& theme) {
    return InsertListViewColumns(list, labels, widths, theme.dpi, theme.display_preferences.text_scale);
}

// Replace an unsorted string combo's items, preserving the index or selecting the first item.
// The caller reports failures.
inline HRESULT ReplaceComboBoxItems(HWND combo, std::span<const wchar_t* const> items) noexcept {
    if (!::IsWindow(combo)) return HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
    std::array<wchar_t, 32> name{};
    if (!::GetClassNameW(combo, name.data(), gsl::narrow_cast<int>(name.size())) ||
        std::wcscmp(name.data(), L"ComboBox") != 0) return E_INVALIDARG;
    const LONG_PTR style = ::GetWindowLongPtrW(combo, GWL_STYLE);
    if ((style & CBS_SORT) != 0 ||
        ((style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) != 0 && (style & CBS_HASSTRINGS) == 0)) return E_INVALIDARG;
    for (const auto* item : items) {
        if (!item) return E_INVALIDARG;
    }
    const LRESULT selection = ::SendMessageW(combo, CB_GETCURSEL, 0, 0);
    ::SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto* item : items) {
        const LRESULT result = ::SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
        if (result == CB_ERRSPACE) return E_OUTOFMEMORY;
        if (result == CB_ERR) return E_FAIL;
    }
    if (!items.empty()) {
        const auto index = selection >= 0 && gsl::narrow_cast<size_t>(selection) < items.size() ? selection : 0;
        if (::SendMessageW(combo, CB_SETCURSEL, gsl::narrow_cast<WPARAM>(index), 0) == CB_ERR) return E_FAIL;
    }
    return S_OK;
}

// Copy wide text to the clipboard as CF_UNICODETEXT, replacing embedded NULs with U+2400.
inline ULONG CopyTextToClipboard(HWND owner, std::wstring_view text) noexcept {
    if (text.size() >= (std::numeric_limits<SIZE_T>::max() / sizeof(wchar_t))) return ERROR_BUFFER_OVERFLOW;
    const SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
    ScopedGlobalAlloc memory(::GlobalAlloc(GMEM_MOVEABLE, bytes));
    if (!memory) {
        const DWORD error = ::GetLastError();
        return error ? error : ERROR_NOT_ENOUGH_MEMORY;
    }
    {
        const ScopedGlobalLock<wchar_t> buffer(memory.Get());
        if (!buffer) return buffer.Error();
        const std::span<wchar_t> dst(buffer.Get(), text.size() + 1);
        for (size_t i = 0; i < text.size(); ++i) {
            const wchar_t ch = gsl::at(text, i);
            gsl::at(dst, i) = ch == L'\0' ? L'\x2400' : ch;
        }
        dst.back() = L'\0';
    }
    ULONG last_open_error = ERROR_ACCESS_DENIED;
    for (int attempt = 0;
         attempt < kClipboardOpenAttempts;
         ++attempt) {
        const ScopedClipboard clip(owner);
        if (!clip) {
            last_open_error = clip.Error();
            const HWND clip_owner = ::GetOpenClipboardWindow();
            const DWORD holder_tid = clip_owner ? ::GetWindowThreadProcessId(clip_owner, nullptr) : 0;
            // Do not sleep if our own thread holds the clipboard or if the failure is not transient contention.
            if (last_open_error != ERROR_ACCESS_DENIED || holder_tid == ::GetCurrentThreadId()) {
                return last_open_error;
            }
            ::Sleep(
                kClipboardRetryDelayMs);
            continue;
        }
        if (!::EmptyClipboard()) {
            const DWORD error = ::GetLastError();
            return error ? error : ERROR_GEN_FAILURE;
        }
        if (!::SetClipboardData(CF_UNICODETEXT, memory.Get())) {
            const DWORD error = ::GetLastError();
            return error ? error : ERROR_GEN_FAILURE;
        }
        std::ignore = memory.Detach();
        return ERROR_SUCCESS;
    }
    return last_open_error;
}

inline HRESULT ReadClipboardUnicodeBuffer(HGLOBAL memory, std::span<wchar_t> output, size_t& length) noexcept {
    length = 0;
    const SIZE_T bytes = ::GlobalSize(memory);
    if (bytes == 0) {
        const DWORD error = ::GetLastError();
        return HRESULT_FROM_WIN32(error ? error : ERROR_INVALID_DATA);
    }
    const ScopedGlobalLock<const wchar_t> text(memory);
    if (!text) return HRESULT_FROM_WIN32(text.Error());
    const size_t count = bytes / sizeof(wchar_t);
    const std::span prefix(text.Get(), count > output.size() ? output.size() + 1 : count);
    const auto end = std::ranges::find(prefix, L'\0');
    if (end == prefix.end())
        return HRESULT_FROM_WIN32(count > output.size() ? ERROR_INSUFFICIENT_BUFFER : ERROR_INVALID_DATA);
    length = gsl::narrow_cast<size_t>(end - prefix.begin());
    std::ranges::copy(prefix.first(length), output.begin());
    return S_OK;
}

// RAII wrapper for ::BeginPaint(hwnd, &ps) / ::EndPaint(hwnd, &ps).
class ScopedPaintDC final {
public:
    explicit ScopedPaintDC(HWND hwnd) noexcept
        : hwnd_(hwnd), hdc_(::BeginPaint(hwnd, &ps_)) {}

    ~ScopedPaintDC() noexcept {
        ::EndPaint(hwnd_, &ps_);
    }

    ScopedPaintDC(const ScopedPaintDC&) = delete;
    ScopedPaintDC& operator=(const ScopedPaintDC&) = delete;
    ScopedPaintDC(ScopedPaintDC&&) = delete;
    ScopedPaintDC& operator=(ScopedPaintDC&&) = delete;

    HDC Get() const noexcept { return hdc_; }

private:
    HWND hwnd_ = nullptr;
    PAINTSTRUCT ps_{};
    HDC hdc_ = nullptr;
};

    // Extract signed client/screen coordinates from mouse message LPARAM using gsl::narrow_cast.
constexpr POINT PointFromLParam(LPARAM lparam) noexcept {
    return POINT{
        gsl::narrow_cast<short>(LOWORD(lparam)),
        gsl::narrow_cast<short>(HIWORD(lparam))
    };
}

// Pack a 2D screen POINT into a 32-bit LONG for TSF Global Compartment storage (returns 0 only for (0,0)).
constexpr LONG PackScreenPointToLong(POINT pt) noexcept {
    const auto ux = gsl::narrow_cast<uint32_t>(
        gsl::narrow_cast<uint16_t>(gsl::narrow_cast<int16_t>(pt.x)));
    const auto uy = gsl::narrow_cast<uint32_t>(
        gsl::narrow_cast<uint16_t>(gsl::narrow_cast<int16_t>(pt.y)));
    return gsl::narrow_cast<LONG>(ux | (uy << 16u));
}

// Unpack a 32-bit LONG from TSF Global Compartment back into a signed 2D screen POINT.
constexpr POINT UnpackLongToScreenPoint(LONG packed) noexcept {
    const auto u = gsl::narrow_cast<uint32_t>(packed);
    return POINT{
        gsl::narrow_cast<LONG>(gsl::narrow_cast<int16_t>(gsl::narrow_cast<uint16_t>(u & 0xFFFFu))),
        gsl::narrow_cast<LONG>(
            gsl::narrow_cast<int16_t>(gsl::narrow_cast<uint16_t>((u >> 16u) & 0xFFFFu)))
    };
}

// Extract client-space coordinates from a mouse message LPARAM (converting screen coordinates if is_non_client is true).
inline POINT ClientPointFromLParam(HWND hwnd, LPARAM lparam, bool is_non_client = false) noexcept {
    POINT pt = PointFromLParam(lparam);
    if (is_non_client && hwnd) {
        ::ScreenToClient(hwnd, &pt);
    }
    return pt;
}

// Standard WM_PAINT wrapper that creates a ScopedPaintDC, queries GetClientRect, and invokes paint_fn(hdc, rc).
template <typename PaintFn>
LRESULT PaintWindowClient(HWND hwnd, PaintFn&& paint_fn) {
    const ScopedPaintDC paint_dc(hwnd);
    RECT rc{};
    ::GetClientRect(hwnd, &rc);
    std::forward<PaintFn>(paint_fn)(paint_dc.Get(), rc);
    return 0;
}

// Bind CREATESTRUCTW::lpCreateParams to GWLP_USERDATA on WM_NCCREATE and retrieve the typed window context pointer.
template <typename T>
T* BindOrGetWindowUserData(HWND hwnd, UINT msg, LPARAM lparam) noexcept {
    if (msg == WM_NCCREATE && lparam != 0) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    return reinterpret_cast<T*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

inline bool IsWindowOnCurrentThread(HWND hwnd) noexcept {
    return hwnd && ::GetWindowThreadProcessId(hwnd, nullptr) == ::GetCurrentThreadId();
}

inline bool CheckWindowOwnerThread(HWND hwnd, std::string_view operation) noexcept {
    if (!hwnd) return true;
    const DWORD owner_thread = ::GetWindowThreadProcessId(hwnd, nullptr);
    if (owner_thread == 0) {
        const DWORD error = ::GetLastError();
        QIQI_LOG_WARN("{}: GetWindowThreadProcessId failed (error={})", operation, error);
        return false;
    }
    if (owner_thread != ::GetCurrentThreadId()) {
        QIQI_LOG_WARN("{}: window destruction rejected on wrong thread (owner_thread={}, current_thread={})",
                      operation, owner_thread, ::GetCurrentThreadId());
        return false;
    }
    return true;
}

inline bool DestroyWindowOnOwnerThread(ScopedWindow& window, std::string_view operation) noexcept {
    const HWND hwnd = window.Get();
    if (!hwnd) return true;
    if (!CheckWindowOwnerThread(hwnd, operation)) return false;
    if (!::DestroyWindow(hwnd)) {
        const DWORD error = ::GetLastError();
        QIQI_LOG_WARN("{}: DestroyWindow failed (error={})", operation, error);
        return false;
    }
    if (window.Get() == hwnd) std::ignore = window.Detach();
    return true;
}

inline bool TryGetSystemUiFont(LOGFONTW& font) noexcept {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    if (!::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
        const DWORD error = ::GetLastError();
        QIQI_LOG_ERROR("System UI font query failed (error={})", error);
        return false;
    }
    font = metrics.lfMessageFont;
    return true;
}

inline std::wstring_view LogFontFaceNameView(
    const LOGFONTW& font) noexcept {
    const wchar_t* const first = std::data(font.lfFaceName);
    return {
        first,
        ::wcsnlen(first, std::size(font.lfFaceName))};
}

struct CandidateFontGdiLookup final {
    std::wstring_view family;
    bool found = false;
};

inline int CALLBACK CandidateFontGdiEnumProc(
    const LOGFONTW* font, const TEXTMETRICW*, DWORD, LPARAM data) noexcept {
    if (!font || data == 0) return 0;
#pragma warning(suppress : 26490)
    auto& query = *reinterpret_cast<CandidateFontGdiLookup*>(data);
    const std::wstring_view candidate = LogFontFaceNameView(*font);
    if (!candidate.empty() && candidate.front() != L'@' &&
        ::CompareStringOrdinal(
            candidate.data(), gsl::narrow_cast<int>(candidate.size()),
            query.family.data(), gsl::narrow_cast<int>(query.family.size()),
            TRUE) == CSTR_EQUAL) {
        query.found = true;
        return 0;
    }
    return 1;
}

inline bool CandidateGdiFontFamilyAvailable(
    std::wstring_view family) noexcept {
    if (family.empty() || family.front() == L'@') return false;
    const ScopedWindowDC dc(nullptr);
    if (!dc) return false;
    LOGFONTW filter{};
    filter.lfCharSet = GB2312_CHARSET;
    CandidateFontGdiLookup query{family};
#pragma warning(suppress : 26490)
    std::ignore = ::EnumFontFamiliesExW(
        dc.Get(),
        &filter,
        &CandidateFontGdiEnumProc,
        reinterpret_cast<LPARAM>(&query),
        0);
    return query.found;
}

inline bool CandidateFontFamilyAvailable(std::wstring_view family) noexcept {
    if (family.empty() || family.front() == L'@' ||
        !IsValidCandidateFontFamily(family)) {
        return false;
    }
    ScopedDWriteFactory factory;
#pragma warning(suppress : 26490)
    HRESULT result = ::DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(factory.Put()));
    if (FAILED(result) || !factory) {
        QIQI_LOG_WARN("Candidate font system collection query failed (hr=0x{:08X})",
            static_cast<unsigned long>(result));
        return CandidateGdiFontFamilyAvailable(family);
    }
    ScopedD2DObject<IDWriteFontCollection> collection;
    result = factory->GetSystemFontCollection(collection.Put(), FALSE);
    if (FAILED(result) || !collection) {
        QIQI_LOG_WARN("Candidate font system collection load failed (hr=0x{:08X})",
            static_cast<unsigned long>(result));
        return CandidateGdiFontFamilyAvailable(family);
    }
    std::array<wchar_t, LF_FACESIZE> name{};
    family.copy(name.data(), family.size());
    UINT32 index = 0;
    BOOL exists = FALSE;
    result = collection->FindFamilyName(name.data(), &index, &exists);
    if (FAILED(result)) {
        QIQI_LOG_WARN("Candidate font family lookup failed (hr=0x{:08X})",
            static_cast<unsigned long>(result));
        return CandidateGdiFontFamilyAvailable(family);
    }
    return exists != FALSE || CandidateGdiFontFamilyAvailable(family);
}

inline constexpr std::wstring_view kYaHeiUiFamily = L"Microsoft YaHei UI";
using UiFontFamilyLookup = bool (*)(std::wstring_view) noexcept;

inline void PreferLocalizedUiFontFace(
    LOGFONTW& font, UiLanguage language, UiFontFamilyLookup lookup = nullptr) noexcept {
    if (ResolveUiLanguage(language) == UiLanguage::ZhCn &&
        (lookup ? lookup(kYaHeiUiFamily) : CandidateFontFamilyAvailable(kYaHeiUiFamily))) {
        wcscpy_s(font.lfFaceName, kYaHeiUiFamily.data());
        font.lfCharSet = DEFAULT_CHARSET;
    }
}

inline bool TryGetLocalizedUiFont(
    UiLanguage language, LOGFONTW& font, UiFontFamilyLookup lookup = nullptr) noexcept {
    if (!TryGetSystemUiFont(font)) return false;
    PreferLocalizedUiFontFace(font, language, lookup);
    return true;
}

inline int CandidateFontHeightPx(
    const CandidateFontPreferences& font, int automatic_height_px,
    UINT dpi, UiTextScale scale) noexcept {
    if (font.point_size == 0) return ScaleDisplayPx(automatic_height_px, dpi, scale);
    const int scaled_dpi = gsl::narrow_cast<int>(dpi) *
        TextScalePercent(scale);
    return std::max(1, ::MulDiv(
        gsl::narrow_cast<int>(font.point_size), scaled_dpi, 7200));
}

inline bool TryBuildCandidateFont(
    const CandidateFontPreferences& font, int automatic_height_px, UINT dpi,
    UiTextScale scale, LOGFONTW& output) noexcept {
    LOGFONTW next{};
    if (font.family.empty()) {
        LOGFONTW system_font{};
        if (!TryGetSystemUiFont(system_font)) return false;
        wcscpy_s(next.lfFaceName, std::data(system_font.lfFaceName));
    } else {
        if (!IsValidCandidateFontFamily(font.family) ||
            font.family.front() == L'@') {
            QIQI_LOG_ERROR("Candidate font family is invalid");
            return false;
        }
        if (!CandidateFontFamilyAvailable(font.family)) {
            QIQI_LOG_WARN("Candidate font family is not installed; using the system UI font");
            return false;
        }
        font.family.copy(
            std::data(next.lfFaceName), font.family.size());
    }
    next.lfHeight = -CandidateFontHeightPx(font, automatic_height_px, dpi, scale);
    next.lfWeight = CandidateFontWeightToGdi(font.weight);
    next.lfItalic = font.italic ? TRUE : FALSE;
    next.lfCharSet = GB2312_CHARSET;
    next.lfQuality = CLEARTYPE_QUALITY;
    output = next;
    return true;
}

inline bool TryBuildCandidateFontWithFallback(
    const CandidateFontPreferences& font, int automatic_height_px, UINT dpi,
    UiTextScale scale, LOGFONTW& output) noexcept {
    return TryBuildCandidateFont(font, automatic_height_px, dpi, scale, output) ||
        TryBuildCandidateFont(
            CandidateFontPreferences{}, automatic_height_px, dpi, scale, output);
}

inline ScopedGdiHandle<HFONT> CreateGdiFont(const LOGFONTW& description) noexcept {
    ScopedGdiHandle<HFONT> font(::CreateFontIndirectW(&description));
    if (!font) {
        // CreateFontIndirectW reports failure through NULL, not a documented last error.
        QIQI_LOG_WARN("CreateFontIndirectW returned NULL (height={}, weight={}, italic={})",
            description.lfHeight, description.lfWeight, description.lfItalic != FALSE);
    }
    return font;
}

inline ScopedGdiHandle<HFONT> CreateCandidateFont(
    const CandidateFontPreferences& font, int automatic_height_px, UINT dpi,
    UiTextScale scale) noexcept {
    LOGFONTW description{};
    if (!TryBuildCandidateFontWithFallback(
            font, automatic_height_px, dpi, scale, description)) {
        return {};
    }
    return CreateGdiFont(description);
}

inline ScopedGdiHandle<HFONT> CreateUiFont(
    const LOGFONTW& face, int height_px, LONG weight = FW_NORMAL, BYTE quality = CLEARTYPE_QUALITY) noexcept {
    LOGFONTW lf{};
    lf.lfHeight = -std::max(1, height_px);
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = quality;
    wcscpy_s(lf.lfFaceName, std::data(face.lfFaceName));
    return CreateGdiFont(lf);
}

// Use the system UI face unless a caller explicitly supplies another face.
inline ScopedGdiHandle<HFONT> CreateUiFont(
    int height_px, LONG weight = FW_NORMAL, BYTE quality = CLEARTYPE_QUALITY) noexcept {
    LOGFONTW system_font{};
    if (!TryGetSystemUiFont(system_font)) return {};
    return CreateUiFont(system_font, height_px, weight, quality);
}

inline void SetChildUiFonts(HWND window, HFONT font) noexcept {
    if (!window) return;
    ::EnumChildWindows(window, [](HWND child, LPARAM handle) noexcept -> BOOL {
        ::SendMessageW(child, WM_SETFONT, handle, FALSE);
        std::array<wchar_t, 64> name{};
        if (::GetClassNameW(child, name.data(), gsl::narrow_cast<int>(name.size())) == 0) {
            QIQI_LOG_WARN("Tool font target class query failed (error={})", ::GetLastError());
        } else if (_wcsicmp(name.data(), TOOLBARCLASSNAMEW) == 0) {
            const auto tooltip = reinterpret_cast<HWND>(::SendMessageW(child, TB_GETTOOLTIPS, 0, 0));
            if (tooltip) ::SendMessageW(tooltip, WM_SETFONT, handle, FALSE);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(font));
}

inline bool UpdateToolWindowDisplay(
    HWND window, FluentD2DThemeContext& theme, ScopedGdiHandle<HFONT>& font,
    DisplayPreferences preferences, UINT dpi, UiLanguage language,
    std::span<const HWND> lists = {}, int font_size = kFluentBodyFontSize) noexcept {
    dpi = dpi ? dpi : 96u;
    preferences = NormalizeDisplayPreferences(preferences);
    LOGFONTW face{};
    if (!TryGetLocalizedUiFont(language, face)) return false;
    constexpr int kColumnScaleReferenceDip = 100;
    const int previous_scale = theme.ScalePx(kColumnScaleReferenceDip);
    const int next_scale = ScaleDisplayPx(kColumnScaleReferenceDip, dpi, preferences.text_scale);
    const bool change_font = !font || theme.dpi != dpi || theme.BodyFontSize() != font_size ||
        theme.display_preferences.text_scale != preferences.text_scale ||
        LogFontFaceNameView(theme.ui_font_face) != LogFontFaceNameView(face);
    ScopedGdiHandle<HFONT> next_font;
    if (change_font) {
        next_font = CreateUiFont(face, ScaleDisplayPx(font_size, dpi, preferences.text_scale));
        if (!next_font) return false;
    }
    theme.UpdateAppearance(dpi, preferences, face, font_size);
    if (next_font) {
        if (window) ::SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(next_font.Get()), FALSE);
        SetChildUiFonts(window, next_font.Get());
    }
    const HFONT applied_font = next_font ? next_font.Get() : font.Get();
    for (const HWND list : lists) {
        ::SendMessageW(ListView_GetHeader(list), WM_SETFONT, reinterpret_cast<WPARAM>(applied_font), FALSE);
    }
    if (next_font) font = std::move(next_font);
    if (previous_scale != next_scale) {
        for (const HWND list : lists) {
            const int count = Header_GetItemCount(ListView_GetHeader(list));
            for (int column = 0; column < count; ++column) {
                const int width = ListView_GetColumnWidth(list, column);
                if (!ListView_SetColumnWidth(list, column, ::MulDiv(width, next_scale, previous_scale))) {
                    QIQI_LOG_WARN("Tool list column rescaling failed (column={})", column);
                    return false;
                }
            }
        }
    }
    return true;
}

inline void SetFluentComboHeights(HWND combo, const FluentD2DThemeContext& theme) noexcept {
    const int height = FluentControlHeight(theme, kFluentComboItemHeight);
    if (::SendMessageW(combo, CB_SETITEMHEIGHT, gsl::narrow_cast<WPARAM>(-1), height) == CB_ERR ||
        ::SendMessageW(combo, CB_SETITEMHEIGHT, 0, height) == CB_ERR) {
        QIQI_LOG_WARN("Tool combo height update failed");
    }
}

inline bool SetFluentListRowHeight(
    HWND list, const FluentD2DThemeContext& theme, ScopedImageList& images, int minimum_height = 0) noexcept {
    const auto* const current = ListView_GetImageList(list, LVSIL_SMALL);
    if (current && current != images.Get()) {
        QIQI_LOG_ERROR("Tool row height cannot replace an externally owned image list");
        return false;
    }
    if (!theme.display_preferences.easy_reading && minimum_height <= 0) {
        if (current) ListView_SetImageList(list, nullptr, LVSIL_SMALL);
        images.Reset();
        return true;
    }
    const int height = std::max(minimum_height, FluentControlHeight(theme, kFluentComboItemHeight));
    int image_width = 0;
    int image_height = 0;
    if (images) {
        if (!::ImageList_GetIconSize(images.Get(), &image_width, &image_height)) {
            QIQI_LOG_ERROR("Tool row-height image-list size query failed");
            return false;
        }
        if (image_height == height) return true;
    }
    ScopedImageList next(::ImageList_Create(1, height, ILC_COLOR32, 1, 0));
    if (!next) {
        QIQI_LOG_ERROR("Tool row-height image list creation failed (error={})", ::GetLastError());
        return false;
    }
    ::SetLastError(ERROR_SUCCESS);
    const LONG_PTR style = ::GetWindowLongPtrW(list, GWL_STYLE);
    if (!::SetWindowLongPtrW(list, GWL_STYLE, style | LVS_SHAREIMAGELISTS) && ::GetLastError() != ERROR_SUCCESS) {
        QIQI_LOG_ERROR("Tool shared image-list style update failed (error={})", ::GetLastError());
        return false;
    }
    ListView_SetImageList(list, next.Get(), LVSIL_SMALL);
    images = std::move(next);
    return true;
}

struct GlyphIconStroke {
    int width_px = 0;
    BYTE alpha = 0;
    COLORREF color = RGB(0, 0, 0);
};

// Create a 32-bit ARGB transparent HICON containing a single centered glyph (no solid background fill).
inline ScopedIcon CreateTransparentGlyphIcon(
    wchar_t ch, int size_px, COLORREF text_color, LONG weight = FW_SEMIBOLD,
    GlyphIconStroke stroke = {}) noexcept {
    const int sz = std::max(16, size_px);
    const int stroke_width = std::max(0, stroke.width_px);
    if (stroke_width >= sz || (stroke_width != 0 && stroke.alpha == 0)) {
        QIQI_LOG_WARN("CreateTransparentGlyphIcon: invalid stroke (width={}, alpha={})",
                      stroke_width, stroke.alpha);
        return {};
    }
    const ScopedWindowDC screen_dc(nullptr);
    if (!screen_dc) {
        return {};
    }
    const ScopedMemoryDC mem_dc(::CreateCompatibleDC(screen_dc.Get()));
    if (!mem_dc) {
        QIQI_LOG_WARN("CreateTransparentGlyphIcon::CreateCompatibleDC failed");
        return {};
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = sz;
    bmi.bmiHeader.biHeight = -sz; // Top-down 32-bit ARGB DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    const ScopedGdiHandle<HBITMAP> color_bmp(
        ::CreateDIBSection(screen_dc.Get(), &bmi, DIB_RGB_COLORS, &bits, nullptr, 0));
    const ScopedGdiHandle<HBITMAP> mask_bmp(::CreateBitmap(sz, sz, 1, 1, nullptr));
    if (!color_bmp || !bits || !mask_bmp) {
        QIQI_LOG_WARN("CreateTransparentGlyphIcon: bitmap creation failed");
        return {};
    }

    const size_t pixel_count = gsl::narrow_cast<size_t>(sz) * gsl::narrow_cast<size_t>(sz);
    std::memset(bits, 0, pixel_count * sizeof(uint32_t));

    {
        const ScopedSelectObject sel_bmp(mem_dc.Get(), color_bmp.Get());
        const int transparent_border =
            stroke_width > 0 ? 1 : 0;
        const int font_height =
            std::max(
                1,
                sz - 2 -
                    (stroke_width +
                        transparent_border) * 2);
        const ScopedGdiHandle<HFONT> font =
            CreateUiFont(font_height, weight, ANTIALIASED_QUALITY);
        if (!sel_bmp || !font) {
            QIQI_LOG_WARN("CreateTransparentGlyphIcon: glyph drawing resources unavailable");
            return {};
        }
        const ScopedSelectObject sel_font(mem_dc.Get(), font.Get());
        if (!sel_font) {
            QIQI_LOG_WARN("CreateTransparentGlyphIcon: font selection failed");
            return {};
        }

        RECT rc{0, 0, sz, sz};
        if (!::SetBkMode(mem_dc.Get(), TRANSPARENT) ||
            ::SetTextColor(mem_dc.Get(), RGB(255, 255, 255)) == CLR_INVALID) {
            QIQI_LOG_WARN("CreateTransparentGlyphIcon: text drawing setup failed");
            return {};
        }
        const std::array<wchar_t, 2> text = {ch, L'\0'};
        if (!::DrawTextW(mem_dc.Get(), text.data(), 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE)) {
            QIQI_LOG_WARN("CreateTransparentGlyphIcon: glyph drawing failed");
            return {};
        }
    }
    if (!::GdiFlush()) {
        QIQI_LOG_WARN("CreateTransparentGlyphIcon: GdiFlush failed");
        return {};
    }
    {
        const ScopedSelectObject sel_mask(mem_dc.Get(), mask_bmp.Get());
        if (!sel_mask || !::PatBlt(mem_dc.Get(), 0, 0, sz, sz, BLACKNESS)) {
            QIQI_LOG_WARN("CreateTransparentGlyphIcon: alpha icon mask initialization failed");
            return {};
        }
    }

    // Convert grayscale glyph intensity into 32-bit premultiplied ARGB with transparent background
    const uint32_t r_fg = GetRValue(text_color);
    const uint32_t g_fg = GetGValue(text_color);
    const uint32_t b_fg = GetBValue(text_color);
#pragma warning(suppress : 26490)
    const std::span<uint32_t> pixels(static_cast<uint32_t*>(bits), pixel_count);
    std::unique_ptr<uint8_t[]> coverage;
    std::span<uint8_t> coverage_pixels;
    if (stroke_width != 0) {
        coverage.reset(new (std::nothrow) uint8_t[pixel_count]);
        if (!coverage) {
            QIQI_LOG_ERROR("CreateTransparentGlyphIcon: glyph stroke allocation failed (hr=0x{:08x})",
                           gsl::narrow_cast<unsigned int>(E_OUTOFMEMORY));
            return {};
        }
        coverage_pixels = std::span<uint8_t>(coverage.get(), pixel_count);
        for (size_t i = 0; i < pixels.size(); ++i) {
            gsl::at(coverage_pixels, i) = gsl::narrow_cast<uint8_t>(
                gsl::at(pixels, i) & 0xFFu);
        }
    }
    if (!coverage) {
        for (uint32_t& pixel : pixels) {
            const uint32_t glyph_alpha = pixel & 0xFFu;
            if (glyph_alpha == 0) {
                pixel = 0;
                continue;
            }
            const uint32_t pr = (r_fg * glyph_alpha) / 255u;
            const uint32_t pg = (g_fg * glyph_alpha) / 255u;
            const uint32_t pb = (b_fg * glyph_alpha) / 255u;
            pixel = (glyph_alpha << 24u) |
                    (pr << 16u) | (pg << 8u) | pb;
        }
    } else {
        const auto scale_channel = [](uint32_t channel, uint32_t alpha) noexcept {
            return (channel * alpha + 127u) / 255u;
        };
        const uint32_t r_stroke = GetRValue(stroke.color);
        const uint32_t g_stroke = GetGValue(stroke.color);
        const uint32_t b_stroke = GetBValue(stroke.color);
        for (size_t i = 0; i < pixels.size(); ++i) {
            const uint32_t glyph_alpha =
                gsl::narrow_cast<uint32_t>(gsl::at(coverage_pixels, i));
            uint32_t widest_coverage = 0;
            const int x = gsl::narrow_cast<int>(i % gsl::narrow_cast<size_t>(sz));
            const int y = gsl::narrow_cast<int>(i / gsl::narrow_cast<size_t>(sz));
            for (int dy = -stroke_width; dy <= stroke_width; ++dy) {
                const int neighbor_y = y + dy;
                if (neighbor_y < 0 || neighbor_y >= sz) continue;
                for (int dx = -stroke_width; dx <= stroke_width; ++dx) {
                    const int neighbor_x = x + dx;
                    if (neighbor_x < 0 || neighbor_x >= sz) continue;
                    widest_coverage = std::max(
                        widest_coverage,
                        gsl::narrow_cast<uint32_t>(
                            gsl::at(
                                coverage_pixels,
                                gsl::narrow_cast<size_t>(
                                    neighbor_y * sz + neighbor_x))));
                }
            }
            const uint32_t stroke_alpha =
                scale_channel(widest_coverage, stroke.alpha);
            const uint32_t inverse_glyph_alpha = 255u - glyph_alpha;
            const uint32_t pr = scale_channel(r_fg, glyph_alpha) +
                scale_channel(scale_channel(r_stroke, stroke_alpha), inverse_glyph_alpha);
            const uint32_t pg = scale_channel(g_fg, glyph_alpha) +
                scale_channel(scale_channel(g_stroke, stroke_alpha), inverse_glyph_alpha);
            const uint32_t pb = scale_channel(b_fg, glyph_alpha) +
                scale_channel(scale_channel(b_stroke, stroke_alpha), inverse_glyph_alpha);
            const uint32_t alpha = glyph_alpha +
                scale_channel(stroke_alpha, inverse_glyph_alpha);
            gsl::at(pixels, i) =
                (alpha << 24u) | (pr << 16u) | (pg << 8u) | pb;
        }
    }

    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = mask_bmp.Get();
    ii.hbmColor = color_bmp.Get();
    ScopedIcon icon(::CreateIconIndirect(&ii));
    if (!icon) {
        const DWORD error = ::GetLastError();
        QIQI_LOG_WARN("CreateTransparentGlyphIcon::CreateIconIndirect failed (error={})", error);
    }
    return icon;
}

// Load a DPI-scaled icon from a module's resource (ID 1 by default), falling back to a transparent
// brand '奇' glyph icon if the module has no icon resource or uses the white taskbar-only icon.
inline ScopedIcon LoadAppIconOrBrandFallback(
    HINSTANCE instance, int size_px, WORD resource_id = 1, bool allow_module_resource = true) noexcept {
    const int sz = std::max(16, size_px);
    if (allow_module_resource && instance) {
        ScopedIcon loaded(static_cast<HICON>(::LoadImageW(
            instance, MAKEINTRESOURCEW(resource_id), IMAGE_ICON, sz, sz, LR_DEFAULTCOLOR)));
        if (loaded) {
            return loaded;
        }
    }
    return CreateTransparentGlyphIcon(L'奇', sz, RGB(35, 105, 200));
}

} // namespace qiqi
