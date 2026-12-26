// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <windows.h>
#include <gsl/gsl>
#include <algorithm>
#include <optional>
#include "common/log/logger.h"
#include "common/support/RAII.h"

namespace qiqi {

class ScopedThreadDpiAwareness final {
public:
    explicit ScopedThreadDpiAwareness(DPI_AWARENESS_CONTEXT context) noexcept {
        if (!context) return;
        const ScopedLastErrorRestore preserve_error;
        ::SetLastError(ERROR_SUCCESS);
        previous_ = ::SetThreadDpiAwarenessContext(context);
        if (!previous_) result_ = LastErrorToHResult();
    }

    ~ScopedThreadDpiAwareness() noexcept {
        if (!previous_) return;
        const ScopedLastErrorRestore preserve_error;
        ::SetLastError(ERROR_SUCCESS);
        if (!::SetThreadDpiAwarenessContext(previous_)) {
            QIQI_LOG_WARN("Restore thread DPI awareness failed (hr=0x{:08x})",
                gsl::narrow_cast<unsigned int>(LastErrorToHResult()));
        }
    }

    ScopedThreadDpiAwareness(const ScopedThreadDpiAwareness&) = delete;
    ScopedThreadDpiAwareness& operator=(const ScopedThreadDpiAwareness&) = delete;
    ScopedThreadDpiAwareness(ScopedThreadDpiAwareness&&) = delete;
    ScopedThreadDpiAwareness& operator=(ScopedThreadDpiAwareness&&) = delete;

    HRESULT Result() const noexcept { return result_; }

private:
    DPI_AWARENESS_CONTEXT previous_ = nullptr;
    HRESULT result_ = S_OK;
};

struct MonitorMetrics {
    RECT work_area{0, 0, 1280, 720};
    UINT dpi = 96;
};

namespace detail {
inline std::optional<MonitorMetrics>& MonitorMetricsOverrideStorage() noexcept {
    static std::optional<MonitorMetrics> override_val;
    return override_val;
}
} // namespace detail

// Allow unit tests to simulate arbitrary multi-monitor work areas (including negative coordinates) and DPIs.
inline void SetMonitorMetricsOverrideForTest(std::optional<MonitorMetrics> metrics) noexcept {
    detail::MonitorMetricsOverrideStorage() = metrics;
}

inline int ScalePxByDpi(int px, UINT dpi) noexcept {
    return ::MulDiv(px, gsl::narrow_cast<int>(dpi > 0 ? dpi : 96u), 96);
}

constexpr UINT ResolveEffectiveDpi(
    DPI_AWARENESS awareness,
    UINT monitor_dpi,
    UINT system_dpi,
    UINT window_dpi = 0) noexcept {
    const auto valid_or_default = [](UINT dpi) constexpr noexcept {
        return dpi > 0 ? dpi : 96u;
    };
    switch (awareness) {
        case DPI_AWARENESS_PER_MONITOR_AWARE:
            return valid_or_default(monitor_dpi);
        case DPI_AWARENESS_SYSTEM_AWARE:
            if (system_dpi > 0) {
                return system_dpi;
            }
            return valid_or_default(window_dpi);
        case DPI_AWARENESS_UNAWARE:
        case DPI_AWARENESS_INVALID:
        default:
            return window_dpi > 0 ? window_dpi : 96u;
    }
}

inline UINT GetDpiForMonitorHandle(HMONITOR mon, HWND fallback_hwnd = nullptr) noexcept {
    if (const auto& ov = detail::MonitorMetricsOverrideStorage(); ov.has_value()) {
        return ov->dpi > 0 ? ov->dpi : 96u;
    }
    UINT monitor_dpi = 96;
    if (mon) {
        if (const HMODULE shcore = ::GetModuleHandleW(L"shcore.dll")) {
            // HRESULT GetDpiForMonitor(HMONITOR hmonitor, MONITOR_DPI_TYPE dpiType, UINT* dpiX, UINT* dpiY);
            // MDT_EFFECTIVE_DPI = 0
            using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            const auto get_dpi = reinterpret_cast<GetDpiForMonitorFn>(
                ::GetProcAddress(shcore, "GetDpiForMonitor"));
            if (get_dpi) {
                UINT dpi_x = 96;
                UINT dpi_y = 96;
                if (SUCCEEDED(get_dpi(mon, 0, &dpi_x, &dpi_y)) && dpi_x > 0) {
                    monitor_dpi = dpi_x;
                }
            }
        }
    }
    UINT window_dpi = 0;
    if (fallback_hwnd && ::IsWindow(fallback_hwnd)) {
        window_dpi = ::GetDpiForWindow(fallback_hwnd);
    }
    const DPI_AWARENESS awareness = ::GetAwarenessFromDpiAwarenessContext(
        ::GetThreadDpiAwarenessContext());
    return ResolveEffectiveDpi(
        awareness, monitor_dpi, ::GetDpiForSystem(), window_dpi);
}

inline HRESULT ReadMonitorWorkArea(HMONITOR monitor, RECT& work_area) noexcept {
    if (!monitor) return E_INVALIDARG;
    const ScopedLastErrorRestore preserve_error;
    MONITORINFO info{.cbSize = sizeof(info)};
    ::SetLastError(ERROR_SUCCESS);
    if (!::GetMonitorInfoW(monitor, &info)) return LastErrorToHResult();
    work_area = info.rcWork;
    return S_OK;
}

inline MonitorMetrics QueryMonitorForPoint(POINT screen_pt, HWND fallback_hwnd = nullptr) noexcept {
    if (const auto& ov = detail::MonitorMetricsOverrideStorage(); ov.has_value()) {
        return *ov;
    }

    MonitorMetrics result{};
    const HMONITOR monitor = ::MonitorFromPoint(screen_pt, MONITOR_DEFAULTTONEAREST);
    if (FAILED(ReadMonitorWorkArea(monitor, result.work_area))) {
        ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &result.work_area, 0);
    }
    result.dpi = GetDpiForMonitorHandle(monitor, fallback_hwnd);
    return result;
}

inline MonitorMetrics QueryActiveMonitor(HWND parent_hwnd = nullptr) noexcept {
    if (const auto& ov = detail::MonitorMetricsOverrideStorage(); ov.has_value()) {
        return *ov;
    }

    RECT rc{};
    if (parent_hwnd && ::IsWindow(parent_hwnd) && ::GetWindowRect(parent_hwnd, &rc)) {
        const POINT center{(rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2};
        return QueryMonitorForPoint(center, parent_hwnd);
    }
    POINT cursor_pt{0, 0};
    ::GetCursorPos(&cursor_pt);
    return QueryMonitorForPoint(cursor_pt, parent_hwnd);
}

// Clamp a window of given size into the target monitor's work_area (supports negative coordinates).
constexpr POINT ClampPointToWorkArea(POINT pos, int width, int height, const RECT& work_area) noexcept {
    const LONG max_x = std::max<LONG>(work_area.left, work_area.right - width);
    const LONG max_y = std::max<LONG>(work_area.top, work_area.bottom - height);
    return POINT{
        std::clamp<LONG>(pos.x, work_area.left, max_x),
        std::clamp<LONG>(pos.y, work_area.top, max_y)
    };
}

constexpr RECT ClampWindowRectToWorkArea(const RECT& window, const RECT& work_area) noexcept {
    const LONG width = std::clamp<LONG>(window.right - window.left, 1, std::max<LONG>(1, work_area.right - work_area.left));
    const LONG height = std::clamp<LONG>(window.bottom - window.top, 1, std::max<LONG>(1, work_area.bottom - work_area.top));
    const POINT origin = ClampPointToWorkArea({window.left, window.top}, width, height, work_area);
    return {origin.x, origin.y, origin.x + width, origin.y + height};
}

// Compute a top-level window's outer bounds centered on `work_area` from desired client dimensions.
inline RECT ComputeCenteredWindowBounds(
    int client_width_px, int client_height_px, DWORD style, DWORD ex_style, const RECT& work_area) noexcept {
    RECT desired{0, 0, std::max(1, client_width_px), std::max(1, client_height_px)};
    ::AdjustWindowRectEx(&desired, style, FALSE, ex_style);
    const int width = desired.right - desired.left;
    const int height = desired.bottom - desired.top;
    const POINT centered{
        (work_area.left + work_area.right - width) / 2,
        (work_area.top + work_area.bottom - height) / 2
    };
    const POINT pos = ClampPointToWorkArea(centered, width, height, work_area);
    return {pos.x, pos.y, pos.x + width, pos.y + height};
}

} // namespace qiqi
