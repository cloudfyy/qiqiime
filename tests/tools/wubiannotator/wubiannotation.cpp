// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/configfixture.h"
#include "common/etw.h"
#include "common/appearance/contrast.h"
#include "common/support/dictcodec.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/ui/dlgutil.h"
#include "common/ui/uiutil.h"
#include "tools/wubiannotator/canvas.h"
#include "tools/wubiannotator/window.h"

#include <commctrl.h>

#include <chrono>
#include <nlohmann/json.hpp>
#include <ranges>
#include <set>

namespace {

using namespace qiqi;
using namespace qiqi::wubi_annotation;

// The third stroke covers the canvas center at any window size.
constexpr std::string_view kOutline = R"({"strokes":["M1 1 H20 V3 H1 Z","M0 10 Q10 14 20 10 L20 12 Q10 16 0 12 Z","M100 340 C300 340 700 340 900 340 V460 H100 Z"],"medians":[[[1,2],[20,2]],[[0,11],[10,13],[20,11]],[[100,400],[900,400]]],"radStrokes":[0]})";
constexpr std::string_view kSingleStrokeOutline =
    R"({"strokes":["M100 500 H900 V600 H100 Z"],"medians":[[[100,550],[900,550]]]})";
constexpr int kExport = 102;
constexpr int kAnnotationFilter = 104;
constexpr int kCharacters = 105;
constexpr int kRoots = 106;
constexpr int kEdit = 110;
constexpr int kClear = 111;
constexpr int kAddUnmarked = 113;
constexpr int kProgress = 114;
constexpr int kDraftName = 115;
constexpr int kStatusText = 116;
constexpr int kRootTitle = 117;
constexpr int kStepText = 118;
constexpr int kRecover = 119;
constexpr int kFirstStroke = 1000;

using Factory = Microsoft::WRL::ComPtr<ID2D1Factory>;

Factory MakeFactory() {
    Factory factory;
    QIQI_TEST_CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())));
    return factory;
}

void TestStrokeGeometry(ID2D1Factory& factory) {
    StrokeOutline path;
    QIQI_TEST_CHECK(ParseStrokePath("M2 3 h8 v7 l-8 0 z", path) == S_OK);
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
    QIQI_TEST_CHECK(CreateStrokeGeometry(factory, path, geometry) == S_OK);
    BOOL inside = FALSE;
    QIQI_TEST_CHECK(geometry->FillContainsPoint(D2D1::Point2F(5, 6), nullptr, &inside) == S_OK && inside);
    QIQI_TEST_CHECK(geometry->FillContainsPoint(D2D1::Point2F(22, 6), nullptr, &inside) == S_OK && !inside);
    QIQI_TEST_CHECK(FAILED(ParseStrokePath("M2 3 Q 5 Z", path)));
    const auto glyph = ParseGlyph(kOutline, L"三");
    QIQI_TEST_CHECK(glyph && glyph->raw_ranges.size() == 3);
}

void TestStrokeHitTesting() {
    auto glyph = ParseGlyph(
        R"({"strokes":["M100 500 H500 V700 H100 Z","M300 400 H700 V600 H300 Z"]})", L"十");
    QIQI_TEST_CHECK(glyph);
    Canvas canvas;
    QIQI_TEST_CHECK(canvas.SetGlyph(std::make_shared<const Glyph>(std::move(*glyph))) == S_OK);

    constexpr RECT bounds{0, 0, 320, 160};
    constexpr POINT first_only{116, 43};
    constexpr POINT overlap{144, 57};
    unsigned stroke = 0;
    QIQI_TEST_CHECK(canvas.HitTest(bounds, first_only, stroke) == S_OK && stroke == 1);
    QIQI_TEST_CHECK(canvas.HitTest(bounds, overlap, stroke) == S_OK && stroke == 2);
    QIQI_TEST_CHECK(canvas.HitTest(bounds, POINT{30, 40}, stroke) == S_FALSE && stroke == 2);

    auto replacement = ParseGlyph(
        R"({"strokes":["M100 100 H500 V300 H100 Z","M300 0 H700 V200 H300 Z"]})", L"二");
    QIQI_TEST_CHECK(replacement);
    QIQI_TEST_CHECK(canvas.SetGlyph(std::make_shared<const Glyph>(std::move(*replacement))) == S_OK);
    constexpr POINT new_first{116, 99};
    QIQI_TEST_CHECK(canvas.HitTest(bounds, first_only, stroke) == S_FALSE && stroke == 2);
    QIQI_TEST_CHECK(canvas.HitTest(bounds, new_first, stroke) == S_OK && stroke == 1);
    QIQI_TEST_CHECK(canvas.SetGlyph(nullptr) == S_OK);
    QIQI_TEST_CHECK(canvas.HitTest(bounds, new_first, stroke) == S_FALSE && stroke == 1);
}

void TestCanvasDrawing() {
    auto glyph = ParseGlyph(kSingleStrokeOutline, L"一");
    QIQI_TEST_CHECK(glyph);
    Canvas canvas;
    QIQI_TEST_CHECK(canvas.SetGlyph(std::make_shared<const Glyph>(std::move(*glyph))) == S_OK);
    const ScopedMemoryDC dc(::CreateCompatibleDC(nullptr));
    QIQI_TEST_CHECK(dc);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 256;
    info.bmiHeader.biHeight = -256;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    const ScopedGdiHandle<HBITMAP> bitmap(::CreateDIBSection(dc.Get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    QIQI_TEST_CHECK(bitmap && bits);
    const ScopedSelectObject selected(dc.Get(), bitmap.Get());
    QIQI_TEST_CHECK(selected);
    const RECT bounds{0, 0, 256, 256};
    const COLORREF ink = ::GetSysColor(COLOR_WINDOWTEXT);
    const std::array colors{ink == RGB(215, 54, 72) ? RGB(50, 80, 175) : RGB(215, 54, 72)};
    QIQI_TEST_CHECK(canvas.Draw(dc.Get(), bounds, colors, WritingStroke{0, 0.5f}) == S_OK);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 90) == ink);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 195, 90) == colors.front());
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 66) == ::GetSysColor(COLOR_WINDOW));

    QIQI_TEST_CHECK(canvas.Draw(dc.Get(), bounds, colors, std::nullopt) == S_OK);
    const COLORREF edge = ::GetPixel(dc.Get(), 55, 78);
    const auto root_strokes = std::bitset<kMaxStrokes>{}.set(0);
    QIQI_TEST_CHECK(canvas.Draw(dc.Get(), bounds, colors, std::nullopt, root_strokes, 0) == S_OK);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 78) != edge);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 90) == colors.front());

    auto untraced = ParseGlyph(R"({"strokes":["M100 500 H900 V600 H100 Z"]})", L"一");
    QIQI_TEST_CHECK(untraced);
    QIQI_TEST_CHECK(canvas.SetGlyph(std::make_shared<const Glyph>(std::move(*untraced))) == S_OK);
    QIQI_TEST_CHECK(canvas.Draw(dc.Get(), bounds, colors, WritingStroke{0, 0.5f}) == S_OK);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 195, 90) == ink);
    QIQI_TEST_CHECK(::GetPixel(dc.Get(), 55, 66) == ::GetSysColor(COLOR_WINDOW));

    auto divided = ParseGlyph(
        R"({"strokes":["M100 500 H300 V600 H100 Z","M400 500 H600 V600 H400 Z","M700 500 H900 V600 H700 Z"]})",
        L"三");
    QIQI_TEST_CHECK(divided && canvas.SetGlyph(std::make_shared<const Glyph>(std::move(*divided))) == S_OK);
    const COLORREF fill = ::GetSysColor(COLOR_HIGHLIGHT) == colors.front() ? ink : colors.front();
    const std::array group_colors{fill, fill, fill};
    const auto edges = [&](const std::bitset<kMaxStrokes>& strokes) {
        QIQI_TEST_CHECK(canvas.Draw(dc.Get(), bounds, group_colors, std::nullopt, strokes) == S_OK);
        return std::array{::GetPixel(dc.Get(), 55, 78), ::GetPixel(dc.Get(), 125, 78), ::GetPixel(dc.Get(), 195, 78)};
    };
    const auto base = edges({});
    const auto first_group = std::bitset<kMaxStrokes>{}.set(0).set(2);
    const auto second_group = std::bitset<kMaxStrokes>{}.set(1);
    const auto first = edges(first_group);
    QIQI_TEST_CHECK(first.front() != base.front() && gsl::at(first, 1) == gsl::at(base, 1) && first.back() != base.back());
    const auto second = edges(second_group);
    QIQI_TEST_CHECK(second.front() == base.front() && gsl::at(second, 1) != gsl::at(base, 1) && second.back() == base.back());
}

void ClickButton(HWND window, int id) {
    const HWND button = ::GetDlgItem(window, id);
    QIQI_TEST_CHECK(button && ::IsWindowEnabled(button));
    std::ignore = ::SendMessageW(window, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(button));
}

void ClickCanvas(HWND window, bool center = false) {
    const HWND canvas = ::FindWindowExW(window, nullptr, L"QiQiIMEWubiAnnotatorCanvas", nullptr);
    RECT bounds{};
    QIQI_TEST_CHECK(canvas && ::GetClientRect(canvas, &bounds) && !::IsRectEmpty(&bounds));
    const LPARAM point = center ? MAKELPARAM(bounds.right / 2, bounds.bottom / 2) : 0;
    std::ignore = ::SendMessageW(canvas, WM_LBUTTONUP, 0, point);
}

void SelectAnnotationFilter(HWND window, WPARAM selection) {
    const HWND filter = ::GetDlgItem(window, kAnnotationFilter);
    QIQI_TEST_CHECK(filter &&
        ::SendMessageW(filter, CB_SETCURSEL, selection, 0) == gsl::narrow_cast<LRESULT>(selection));
    std::ignore = ::SendMessageW(window, WM_COMMAND, MAKEWPARAM(kAnnotationFilter, CBN_SELCHANGE),
        reinterpret_cast<LPARAM>(filter));
}

void WaitForEnabled(HWND window, int id) {
    QIQI_TEST_CHECK(test::PumpThreadMessagesUntil([window, id]() noexcept {
        return ::IsWindowEnabled(::GetDlgItem(window, id)) != FALSE;
    }, 10000, window));
}

void TestRecentStroke(HWND window, HWND query) {
    constexpr int kPlay = 107;
    constexpr int kNext = 108;
    constexpr int kWrite = 109;
    const HWND edit = ::GetDlgItem(window, kEdit);
    QIQI_TEST_CHECK(edit && test::ControlText(edit) == L"Return to annotation" && !::IsWindowEnabled(edit));
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"三"));
    WaitForEnabled(window, kFirstStroke + 2);

    const std::array numbers{::GetDlgItem(window, kFirstStroke),
        ::GetDlgItem(window, kFirstStroke + 1), ::GetDlgItem(window, kFirstStroke + 2)};
    std::array<unsigned, numbers.size()> writes{};
    constexpr UINT_PTR kCaptionSubclassId = 1;
    const auto count_text = [](HWND control, UINT message, WPARAM wp, LPARAM lp,
                               UINT_PTR, DWORD_PTR context) noexcept -> LRESULT {
        if (message == WM_SETTEXT) ++*reinterpret_cast<unsigned*>(context);
        return ::DefSubclassProc(control, message, wp, lp);
    };
    for (size_t i = 0; i < numbers.size(); ++i) {
        QIQI_TEST_CHECK(::SetWindowSubclass(gsl::at(numbers, i), count_text, kCaptionSubclassId,
            reinterpret_cast<DWORD_PTR>(&gsl::at(writes, i))));
    }
    const auto remove_subclasses = gsl::finally([&]() noexcept {
        for (HWND number : numbers) {
            QIQI_TEST_CHECK_CLEANUP(::RemoveWindowSubclass(number, count_text, kCaptionSubclassId));
        }
    });
    const auto check = [&](std::wstring_view first, std::wstring_view second, std::array<unsigned, 3> expected) {
        QIQI_TEST_CHECK(test::ControlText(numbers.front()) == first);
        QIQI_TEST_CHECK(test::ControlText(gsl::at(numbers, 1)) == second);
        QIQI_TEST_CHECK(writes == expected);
        writes.fill(0);
    };
    ClickButton(window, kFirstStroke);
    check(L"1*", L"2", {1, 0, 0});
    ClickButton(window, kFirstStroke + 1);
    check(L"1", L"2*", {1, 1, 0});
    for (const int play : {kPlay, kWrite}) {
        ClickButton(window, play);
        check(L"1", L"2", {0, 1, 0});
        QIQI_TEST_CHECK(!::IsWindowEnabled(numbers.front()));
        if (play == kPlay) {
            ClickButton(window, kNext);
            check(L"1", L"2", {0, 0, 0});
        } else {
            const HWND step = ::GetDlgItem(window, kStepText);
            QIQI_TEST_CHECK(test::PumpThreadMessagesUntil([step] {
                return test::ControlText(step).starts_with(L"Stroke order complete.");
            }, 10000, window));
            check(L"1", L"2", {0, 0, 0});
        }
        ClickCanvas(window, play == kWrite);
        check(L"1", L"2*", {0, 1, 0});
        QIQI_TEST_CHECK(::IsWindowEnabled(numbers.front()));
    }
    ClickCanvas(window, true);
    check(L"1", L"2", {0, 1, 1});
    QIQI_TEST_CHECK(test::ControlText(numbers.back()) == L"3*");
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"x"));
    check(L"1", L"2", {0, 0, 1});
}

void TestAddUnmarked(HWND window, HWND query) {
    constexpr WPARAM kMarked = 2;
    const HWND filter = ::GetDlgItem(window, kAnnotationFilter);
    const HWND list = ::GetDlgItem(window, kCharacters);
    SelectAnnotationFilter(window, kMarked);
    ClickButton(window, kAddUnmarked);
    QIQI_TEST_CHECK(test::ControlText(query).empty() && test::ControlText(filter) == L"Unmarked");
    QIQI_TEST_CHECK(::SendMessageW(list, LB_GETCOUNT, 0, 0) == 20);
    QIQI_TEST_CHECK(::SendMessageW(list, LB_GETCURSEL, 0, 0) == 0);
    WaitForEnabled(window, kFirstStroke);
}

void CheckProgress(HWND window, std::wstring_view expected) {
    const HWND progress = ::GetDlgItem(window, kProgress);
    QIQI_TEST_CHECK(progress && test::ControlText(progress) == expected);
    RECT counts{}, status{};
    QIQI_TEST_CHECK(::GetWindowRect(progress, &counts) &&
        ::GetWindowRect(::GetDlgItem(window, kStatusText), &status));
    QIQI_TEST_CHECK(status.top == counts.top && status.bottom == counts.bottom && status.right <= counts.left);

    const ScopedWindowDC dc(progress);
    const ScopedSelectObject font(dc.Get(), reinterpret_cast<HFONT>(::SendMessageW(progress, WM_GETFONT, 0, 0)));
    SIZE text{};
    QIQI_TEST_CHECK(dc && font && ::GetTextExtentPoint32W(
        dc.Get(), expected.data(), gsl::narrow_cast<int>(expected.size()), &text));
    QIQI_TEST_CHECK(text.cx <= counts.right - counts.left);
}

void TestCoverageFilters(HWND window, HWND query) {
    constexpr WPARAM kPartial = 3;
    constexpr WPARAM kComplete = 4;
    constexpr std::wstring_view partial_counts = L"Unmarked 6762  ·  Partial 1  ·  Complete 0  ·  Total 6763";
    constexpr std::wstring_view complete_counts = L"Unmarked 6762  ·  Partial 0  ·  Complete 1  ·  Total 6763";
    RECT window_bounds{};
    MINMAXINFO limits{};
    std::ignore = ::SendMessageW(window, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&limits));
    constexpr UINT resize_flags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
    QIQI_TEST_CHECK(::GetWindowRect(window, &window_bounds) && limits.ptMinTrackSize.x > 0 &&
        ::SetWindowPos(window, nullptr, 0, 0, limits.ptMinTrackSize.x,
            window_bounds.bottom - window_bounds.top, resize_flags));
    const auto restore_size = gsl::finally([&]() noexcept {
        QIQI_TEST_CHECK_CLEANUP(::SetWindowPos(window, nullptr, 0, 0, window_bounds.right - window_bounds.left,
            window_bounds.bottom - window_bounds.top, resize_flags));
    });
    const HWND list = ::GetDlgItem(window, kCharacters);
    const HWND step = ::GetDlgItem(window, kStepText);
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"三"));
    WaitForEnabled(window, kFirstStroke);
    QIQI_TEST_CHECK(test::ControlText(step).starts_with(L"Complete:"));
    CheckProgress(window, complete_counts);
    ClickButton(window, kFirstStroke + 2);
    const auto description = test::ControlText(step);
    QIQI_TEST_CHECK(description.starts_with(L"Partially marked:") && description.contains(L"Unassigned strokes: 3"));
    CheckProgress(window, partial_counts);
    SelectAnnotationFilter(window, kPartial);
    QIQI_TEST_CHECK(::SendMessageW(list, LB_GETCOUNT, 0, 0) == 1);
    ClickButton(window, kFirstStroke + 2);
    QIQI_TEST_CHECK(test::ControlText(step).starts_with(L"Complete:"));
    CheckProgress(window, complete_counts);
    QIQI_TEST_CHECK(::SendMessageW(list, LB_GETCURSEL, 0, 0) == 0);
    SelectAnnotationFilter(window, kComplete);
    QIQI_TEST_CHECK(::SendMessageW(list, LB_GETCOUNT, 0, 0) == 1);
    SelectAnnotationFilter(window, kPartial);
    QIQI_TEST_CHECK(::SendMessageW(list, LB_GETCOUNT, 0, 0) == 0);
    CheckProgress(window, complete_counts);
    SelectAnnotationFilter(window, 0);
    WaitForEnabled(window, kFirstStroke);
}

void TestRootGroupColors(HWND window, HWND query) {
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"藏"));
    WaitForEnabled(window, kFirstStroke);
    const HWND groups = ::GetDlgItem(window, kRoots);
    const LRESULT count = ::SendMessageW(groups, LB_GETCOUNT, 0, 0);
    QIQI_TEST_CHECK(groups && count == 11);
    RECT bounds{};
    const auto row_height = gsl::narrow_cast<int>(::SendMessageW(groups, LB_GETITEMHEIGHT, 0, 0));
    QIQI_TEST_CHECK(row_height > 0 && ::GetClientRect(groups, &bounds));

    const ScopedWindowDC screen(groups);
    QIQI_TEST_CHECK(screen);
    const ScopedMemoryDC dc(::CreateCompatibleDC(screen.Get()));
    const ScopedGdiHandle<HBITMAP> bitmap(::CreateCompatibleBitmap(screen.Get(), bounds.right, row_height));
    QIQI_TEST_CHECK(dc && bitmap);
    const ScopedSelectObject selected(dc.Get(), bitmap.Get());
    QIQI_TEST_CHECK(selected);
    const COLORREF background = ::GetSysColor(COLOR_WINDOW);
    const int swatch_x = ScalePxByDpi(14, ::GetDpiForWindow(window));
    std::set<COLORREF> colors;
    for (UINT index = 0; index < gsl::narrow_cast<UINT>(count); ++index) {
        const DRAWITEMSTRUCT draw{ODT_LISTBOX, kRoots, index, ODA_DRAWENTIRE, 0, groups, dc.Get(),
            {0, 0, bounds.right, row_height}, 0};
        QIQI_TEST_CHECK(::SendMessageW(window, WM_DRAWITEM, kRoots, reinterpret_cast<LPARAM>(&draw)) == TRUE);
        const COLORREF color = ::GetPixel(dc.Get(), swatch_x, row_height / 2);
        QIQI_TEST_CHECK(color != CLR_INVALID && color != background && colors.insert(color).second);
    }
}

void TestRootGroups(HWND window, HWND query) {
    constexpr int kNext = 108;
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"鼎"));
    WaitForEnabled(window, kFirstStroke);
    const HWND groups = ::GetDlgItem(window, kRoots);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETCOUNT, 0, 0) == 4);
    RECT title_bounds{}, group_bounds{}, bounds{};
    QIQI_TEST_CHECK(::GetWindowRect(::GetDlgItem(window, kRootTitle), &title_bounds) &&
        ::GetWindowRect(groups, &group_bounds) && group_bounds.top == title_bounds.bottom);
    const auto row_height = gsl::narrow_cast<int>(::SendMessageW(groups, LB_GETITEMHEIGHT, 0, 0));
    QIQI_TEST_CHECK(row_height > 0 && ::GetClientRect(groups, &bounds) && bounds.bottom >= 4 * row_height);
    const auto label = [groups](WPARAM index) {
        std::array<wchar_t, 64> text{};
        const auto length = ::SendMessageW(groups, LB_GETTEXTLEN, index, 0);
        QIQI_TEST_CHECK(length > 0 && gsl::narrow_cast<size_t>(length) < text.size());
        QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTEXT, index, reinterpret_cast<LPARAM>(text.data())) == length);
        return std::wstring(text.data());
    };
    QIQI_TEST_CHECK(label(0) == L"目:H · 0 strokes" && label(1) == L"左下竖折:N · 0 strokes");
    ClickButton(window, kFirstStroke);
    QIQI_TEST_CHECK(label(0) == L"目:H · 1 strokes");
    const auto details = test::ControlText(::GetDlgItem(window, kStepText));
    QIQI_TEST_CHECK(details.contains(L"Empty root groups: #2 左下竖折:N") && !details.contains(L"Unassigned strokes"));
    const HWND canvas = ::FindWindowExW(window, nullptr, L"QiQiIMEWubiAnnotatorCanvas", nullptr);
    ::ShowWindow(window, SW_SHOWNOACTIVATE);
    const auto hide = gsl::finally([window]() noexcept { ::ShowWindow(window, SW_HIDE); });
    QIQI_TEST_CHECK(canvas && ::IsWindowVisible(canvas) && ::ValidateRect(canvas, nullptr));
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_SETCURSEL, 1, 0) == 1);
    std::ignore = ::SendMessageW(window, WM_COMMAND, MAKEWPARAM(kRoots, LBN_SELCHANGE),
        reinterpret_cast<LPARAM>(groups));
    QIQI_TEST_CHECK(::GetUpdateRect(canvas, nullptr, FALSE));
    ClickButton(window, kFirstStroke);
    QIQI_TEST_CHECK(label(0) == L"目:H · 0 strokes" && label(1) == L"左下竖折:N · 1 strokes");
    const HWND edit = ::GetDlgItem(window, kEdit);
    ClickButton(window, kNext);
    QIQI_TEST_CHECK(!::IsWindowEnabled(groups) && ::SendMessageW(groups, LB_GETCURSEL, 0, 0) == 0);
    QIQI_TEST_CHECK(::IsWindowEnabled(edit));
    std::ignore = ::SetFocus(edit);
    QIQI_TEST_CHECK(::GetFocus() == edit);
    ClickButton(window, kEdit);
    QIQI_TEST_CHECK(!::IsWindowEnabled(edit) && ::GetFocus() == groups &&
        ::SendMessageW(groups, LB_GETCURSEL, 0, 0) == 1);
    ClickButton(window, kNext);
    const HWND step_button = ::GetDlgItem(window, kNext);
    MSG escape{.hwnd = step_button, .message = WM_KEYDOWN, .wParam = VK_ESCAPE};
    QIQI_TEST_CHECK(::IsDialogMessageW(window, &escape));
    QIQI_TEST_CHECK(::IsWindowEnabled(groups) && !::IsWindowEnabled(edit) &&
        ::SendMessageW(groups, LB_GETCURSEL, 0, 0) == 1 && label(1) == L"左下竖折:N · 1 strokes");
    ClickButton(window, kFirstStroke);
    QIQI_TEST_CHECK(label(1) == L"左下竖折:N · 0 strokes");
}

void CheckRootCursorColor(HCURSOR cursor, size_t root) {
    ICONINFO icon{};
    QIQI_TEST_CHECK(cursor && ::GetIconInfo(cursor, &icon));
    const ScopedGdiHandle<HBITMAP> color(icon.hbmColor);
    const ScopedGdiHandle<HBITMAP> mask(icon.hbmMask);
    QIQI_TEST_CHECK(!icon.fIcon && color && mask);
    BITMAP bitmap{};
    QIQI_TEST_CHECK(::GetObjectW(color.Get(), sizeof(bitmap), &bitmap) == sizeof(bitmap) &&
        bitmap.bmWidth > 0 && bitmap.bmHeight > 0);
    const ScopedMemoryDC dc(::CreateCompatibleDC(nullptr));
    QIQI_TEST_CHECK(dc);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = bitmap.bmWidth;
    info.bmiHeader.biHeight = -bitmap.bmHeight;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    const auto width = gsl::narrow_cast<size_t>(bitmap.bmWidth);
    const auto height = gsl::narrow_cast<size_t>(bitmap.bmHeight);
    QIQI_TEST_CHECK(icon.xHotspot > 0 && icon.xHotspot < width && icon.yHotspot > 0 && icon.yHotspot < height);
    std::vector<RGBQUAD> pixels(width * height);
    const auto read = [&](HBITMAP image) {
        QIQI_TEST_CHECK(::GetDIBits(dc.Get(), image, 0, gsl::narrow_cast<UINT>(height),
            pixels.data(), &info, DIB_RGB_COLORS) == bitmap.bmHeight);
    };
    const auto at = [&](size_t x, size_t y) -> const RGBQUAD& { return gsl::at(pixels, y * width + x); };
    const auto rgb = [](const RGBQUAD& pixel) noexcept { return RGB(pixel.rgbRed, pixel.rgbGreen, pixel.rgbBlue); };
    const auto expected = RootColor(root);
    constexpr auto white = RGB(255, 255, 255);
    const auto is_root = [expected, rgb](const RGBQUAD& pixel) noexcept {
        return pixel.rgbReserved == 255 && rgb(pixel) == expected;
    };
    read(color.Get());
    QIQI_TEST_CHECK(is_root(at(icon.xHotspot, icon.yHotspot)) &&
        is_root(at(icon.xHotspot / 2, icon.yHotspot)) && is_root(at(icon.xHotspot, icon.yHotspot / 2)));
    QIQI_TEST_CHECK(pixels.front().rgbReserved == 0);
    QIQI_TEST_CHECK(std::ranges::all_of(pixels, [&](const RGBQUAD& pixel) {
        return pixel.rgbReserved == 0 || is_root(pixel) || (pixel.rgbReserved == 255 && rgb(pixel) == white);
    }));
    read(mask.Get());
    QIQI_TEST_CHECK(rgb(pixels.front()) == white && rgb(at(icon.xHotspot, icon.yHotspot)) == RGB(0, 0, 0));
}

void TestRootGroupScroll(HWND window, HWND query) {
    constexpr int kNext = 108;
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"丽"));
    WaitForEnabled(window, kFirstStroke + 2);
    const HWND groups = ::GetDlgItem(window, kRoots);
    QIQI_TEST_CHECK(groups && ::SendMessageW(groups, LB_GETCOUNT, 0, 0) == 5);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETCURSEL, 0, 0) == 0);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_SETTOPINDEX, 1, 0) != LB_ERR);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTOPINDEX, 0, 0) == 1);
    ClickCanvas(window, true);
    QIQI_TEST_CHECK(test::ControlText(::GetDlgItem(window, kStepText)).contains(L"Just marked: stroke 3"));
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTOPINDEX, 0, 0) == 1);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETCURSEL, 0, 0) == 0);

    const HWND canvas = ::FindWindowExW(window, nullptr, L"QiQiIMEWubiAnnotatorCanvas", nullptr);
    QIQI_TEST_CHECK(canvas);
    const auto restore_cursor = gsl::finally([cursor = ::GetCursor()]() noexcept { ::SetCursor(cursor); });
    SetHighContrastOverrideForTest(false);
    const auto restore_contrast = gsl::finally([]() noexcept { SetHighContrastOverrideForTest(std::nullopt); });
    const auto* const arrow = ::LoadCursorW(nullptr, IDC_ARROW);
    QIQI_TEST_CHECK(arrow);
    const auto canvas_cursor = [&] {
        std::ignore = ::SendMessageW(canvas, WM_SETCURSOR, reinterpret_cast<WPARAM>(canvas),
            MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
        return ::GetCursor();
    };
    CheckRootCursorColor(canvas_cursor(), 0);
    const auto switch_group = [&](UINT message, LRESULT expected) {
        std::ignore = ::SendMessageW(canvas, message, 0, 0);
        QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETCURSEL, 0, 0) == expected);
    };
    const HWND step = ::GetDlgItem(window, kStepText);
    const auto marked = test::ControlText(step);
    switch_group(WM_MBUTTONUP, 0);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_SETTOPINDEX, 0, 0) != LB_ERR);
    for (const LRESULT group : {1L, 2L}) switch_group(WM_RBUTTONUP, group);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTOPINDEX, 0, 0) == 0);
    switch_group(WM_RBUTTONUP, 3);
    RECT viewport{};
    const LRESULT row_height = ::SendMessageW(groups, LB_GETITEMHEIGHT, 0, 0);
    QIQI_TEST_CHECK(::GetClientRect(groups, &viewport) && row_height > 0 && viewport.bottom == 4 * row_height);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTOPINDEX, 0, 0) == 1);
    switch_group(WM_RBUTTONUP, 4);
    CheckRootCursorColor(canvas_cursor(), 4);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTOPINDEX, 0, 0) == 1);
    switch_group(WM_RBUTTONUP, 4);
    switch_group(WM_MBUTTONUP, 3);
    CheckRootCursorColor(canvas_cursor(), 3);
    QIQI_TEST_CHECK(test::ControlText(step) == marked);
    ClickButton(window, kNext);
    QIQI_TEST_CHECK(canvas_cursor() == arrow);
    switch_group(WM_RBUTTONUP, 0);
    QIQI_TEST_CHECK(!::IsWindowEnabled(groups));
    ClickButton(window, kEdit);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETCURSEL, 0, 0) == 3);
    SetHighContrastOverrideForTest(true);
    QIQI_TEST_CHECK(canvas_cursor() == arrow);
    SetHighContrastOverrideForTest(false);
    CheckRootCursorColor(canvas_cursor(), 3);
    switch_group(WM_RBUTTONUP, 4);
    ClickButton(window, kFirstStroke);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTOPINDEX, 0, 0) == 1);
    QIQI_TEST_CHECK(test::ControlText(step).starts_with(L"Partially marked: 2/4"));
    for (const LRESULT group : {3L, 2L, 1L, 0L}) switch_group(WM_MBUTTONUP, group);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTOPINDEX, 0, 0) == 0);
    for (const LRESULT group : {1L, 2L, 3L, 4L}) switch_group(WM_RBUTTONUP, group);
    ClickButton(window, kClear);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETCURSEL, 0, 0) == 0);
    QIQI_TEST_CHECK(::SendMessageW(groups, LB_GETTOPINDEX, 0, 0) == 0);
    ClickButton(window, kFirstStroke);
    QIQI_TEST_CHECK(test::ControlText(::GetDlgItem(window, kStepText)).contains(L"Empty root groups: #2 冂:M"));
}

void TestTwoRootReflow(HWND window, HWND query) {
    const HWND step = ::GetDlgItem(window, kStepText);
    const HWND clear = ::GetDlgItem(window, kClear);
    ::ShowWindow(window, SW_SHOWNOACTIVATE);
    const auto hide = gsl::finally([window]() noexcept { ::ShowWindow(window, SW_HIDE); });
    QIQI_TEST_CHECK(::IsWindowVisible(step));
    struct Reflow {
        HWND button;
        bool overlapped = false;
        bool preserved_pixels_or_redrew = false;
    };
#pragma warning(suppress : 26496) // The window subclass updates this through DWORD_PTR.
    Reflow reflow{clear};
    const auto observe = [](HWND control, UINT message, WPARAM wp, LPARAM lp,
                             UINT_PTR, DWORD_PTR context) noexcept -> LRESULT {
        if (message == WM_WINDOWPOSCHANGING && lp) {
            const auto& position = *reinterpret_cast<const WINDOWPOS*>(lp);
            auto& trace = *reinterpret_cast<Reflow*>(context);
            RECT old_text{}, button{}, overlap{};
            QIQI_TEST_CHECK(::GetWindowRect(control, &old_text) && ::GetWindowRect(trace.button, &button));
            if (!(position.flags & SWP_NOMOVE) && ::IntersectRect(&overlap, &old_text, &button)) {
                trace.overlapped = true;
                constexpr UINT kDeferredPaint = SWP_NOCOPYBITS | SWP_NOREDRAW;
                trace.preserved_pixels_or_redrew |= (position.flags & kDeferredPaint) != kDeferredPaint;
                // Discard earlier invalidation from the text change.
                QIQI_TEST_CHECK(::ValidateRect(control, nullptr));
            }
        }
        return ::DefSubclassProc(control, message, wp, lp);
    };
    QIQI_TEST_CHECK(::SetWindowSubclass(step, observe, 1, reinterpret_cast<DWORD_PTR>(&reflow)));
    const auto remove_subclass = gsl::finally([step, observe]() noexcept {
        QIQI_TEST_CHECK_CLEANUP(::RemoveWindowSubclass(step, observe, 1));
    });
    QIQI_TEST_CHECK(::SetWindowTextW(query, L"不"));
    WaitForEnabled(window, kFirstStroke);
    QIQI_TEST_CHECK(reflow.overlapped && !reflow.preserved_pixels_or_redrew);
    QIQI_TEST_CHECK(test::ControlText(step) == L"Unmarked: 0/2 coded roots marked (unreviewed draft)");
    RECT button_bounds{}, step_bounds{}, update{}, client{};
    QIQI_TEST_CHECK(::GetWindowRect(clear, &button_bounds) && ::GetWindowRect(step, &step_bounds) &&
        step_bounds.top > button_bounds.bottom);
    QIQI_TEST_CHECK(::GetClientRect(step, &client));
    QIQI_TEST_CHECK(::GetUpdateRect(step, &update, FALSE));
    QIQI_TEST_CHECK(::EqualRect(&client, &update));
}

thread_local std::wstring draft_export_path;

BOOL WINAPI SelectDraftExportPath(OPENFILENAMEW* dialog) {
    if (draft_export_path.empty()) return FALSE;
    QIQI_TEST_CHECK(wcscpy_s(dialog->lpstrFile, dialog->nMaxFile, draft_export_path.c_str()) == 0);
    return TRUE;
}

DWORD WINAPI DraftDialogCancelled() noexcept { return ERROR_SUCCESS; }

void TestUnsavedDraftTitle(HWND window) {
    std::filesystem::path root;
    QIQI_TEST_CHECK(GetAppDataDirectoryResult(root) == S_OK && std::filesystem::is_directory(root));
    const dialog_detail::ScopedFileDialogApiOverrideForTest picker({
        .save = &SelectDraftExportPath,
        .error = &DraftDialogCancelled,
    });
    const auto restore_path = gsl::finally([previous = std::move(draft_export_path)]() mutable noexcept {
        draft_export_path.swap(previous);
    });
    draft_export_path.clear();
    ClickButton(window, kExport);
    QIQI_TEST_CHECK(test::ControlText(window) == L"glyph annotator *");

    draft_export_path = root.wstring();
    ClickButton(window, kExport);
    QIQI_TEST_CHECK(test::ControlText(::GetDlgItem(window, kStatusText)).starts_with(L"Could not save the annotation draft."));
    QIQI_TEST_CHECK(test::ControlText(window) == L"glyph annotator *");

    const auto saved = root / L"title-test.json";
    draft_export_path = saved.wstring();
    ClickButton(window, kExport);
    QIQI_TEST_CHECK(std::filesystem::is_regular_file(saved));
    QIQI_TEST_CHECK(test::ControlText(window) == L"glyph annotator");
    ClickButton(window, kFirstStroke);
    QIQI_TEST_CHECK(test::ControlText(window) == L"glyph annotator *");
}

struct StartupExpectation {
    const wchar_t* filter;
    wchar_t character;
};

thread_local const StartupExpectation* startup_expectation = nullptr;

void TestStartupResume(const std::filesystem::path& table, const std::filesystem::path& cache,
    const std::filesystem::path& draft) {
    const auto instance = ::GetModuleHandleW(nullptr);
    const auto run = [&](bool include_unmarked, bool include_partial, StartupExpectation expected) {
        Document seed;
        QIQI_TEST_CHECK(seed.OpenTable(table) && seed.SetGlyphFolder(cache));
        const auto first = seed.Select(L"丁");
        const auto last = seed.Select(L"一");
        QIQI_TEST_CHECK(first && last && seed.Toggle(*first, 0, 1) && seed.Toggle(*last, 0, 1));
        if (include_unmarked) {
            const auto names = seed.Filter(L"不七");
            QIQI_TEST_CHECK(names && names->size() == 2);
        }
        if (include_partial) {
            const auto later = seed.Select(L"丽");
            const auto another = seed.Select(L"上");
            QIQI_TEST_CHECK(later && another && seed.Toggle(*later, 0, 1) && seed.Toggle(*another, 0, 1));
        }
        QIQI_TEST_CHECK(seed.Export(draft));
        const auto reset_expectation = gsl::finally([previous = std::exchange(startup_expectation, &expected)]() noexcept {
            startup_expectation = previous;
        });
        const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
            QIQI_TEST_CHECK(::KillTimer(nullptr, id));
            const HWND window = test::FindThreadWindowByClass(L"QiQiIMEWubiAnnotator");
            QIQI_TEST_CHECK(window && startup_expectation);
            WaitForEnabled(window, kFirstStroke);
            QIQI_TEST_CHECK(test::ControlText(::GetDlgItem(window, kAnnotationFilter)) == startup_expectation->filter);
            const HWND list = ::GetDlgItem(window, kCharacters);
            const auto row = ::SendMessageW(list, LB_GETCURSEL, 0, 0);
            QIQI_TEST_CHECK(row == 0 && ::SendMessageW(list, LB_GETCOUNT, 0, 0) == 2);
            std::array<wchar_t, 2> selected{};
            QIQI_TEST_CHECK(::SendMessageW(list, LB_GETTEXTLEN, 0, 0) == 1 &&
                ::SendMessageW(list, LB_GETTEXT, 0, reinterpret_cast<LPARAM>(selected.data())) == 1 &&
                selected.front() == startup_expectation->character);
            QIQI_TEST_CHECK(::DestroyWindow(window));
        });
        QIQI_TEST_CHECK(timer != 0);
        const auto cleanup = gsl::finally([timer]() noexcept { std::ignore = ::KillTimer(nullptr, timer); });
        QIQI_TEST_CHECK(RunAnnotator(instance, SW_HIDE, table) == 0);
        QIQI_TEST_CHECK(::UnregisterClassW(L"QiQiIMEWubiAnnotatorCanvas", instance));
        QIQI_TEST_CHECK(::UnregisterClassW(L"QiQiIMEWubiAnnotator", instance));
    };
    run(true, true, {L"部分标注", L'丽'});
    run(true, false, {L"未标注", L'不'});
    run(false, false, {L"标注完整", L'丁'});
}

struct AboutMenuItem {
    int count;
    UINT command;
};

AboutMenuItem CheckAboutSystemMenu(HWND window, std::wstring_view expected) {
    QIQI_TEST_CHECK(::GetMenu(window) == nullptr);
    const HMENU menu = ::GetSystemMenu(window, FALSE);
    const int count = ::GetMenuItemCount(menu);
    QIQI_TEST_CHECK(menu && count >= 3);
    QIQI_TEST_CHECK(::GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND) != UINT_MAX);
    const auto position = gsl::narrow_cast<UINT>(count - 1);
    const auto separator = ::GetMenuState(menu, position - 1, MF_BYPOSITION);
    QIQI_TEST_CHECK(separator != UINT_MAX && (separator & MF_SEPARATOR) != 0);
    const UINT command = ::GetMenuItemID(menu, position);
    QIQI_TEST_CHECK(command > 0 && command < 0xf000u);
    std::array<wchar_t, 64> text{};
    const int length = ::GetMenuStringW(menu, command, text.data(), gsl::narrow_cast<int>(text.size()), MF_BYCOMMAND);
    QIQI_TEST_CHECK(length == gsl::narrow_cast<int>(expected.size()) &&
        expected == std::wstring_view(text.data(), gsl::narrow_cast<size_t>(length)));
    return {count, command};
}

void TestAboutSystemCommand(HWND window, UINT command) {
    const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        QIQI_TEST_CHECK(::KillTimer(nullptr, id));
        const HWND dialog = test::FindThreadWindowByClass(kInfoWndClass);
        const HWND owner = test::FindThreadWindowByClass(L"QiQiIMEWubiAnnotator");
        QIQI_TEST_CHECK(dialog && owner && ::GetWindow(dialog, GW_OWNER) == owner && !::IsWindowEnabled(owner));
        QIQI_TEST_CHECK(test::ControlText(dialog) == GetUiStrings(UiLanguage::EnUs).about_title);
        std::ignore = ::SendMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), 0);
    });
    QIQI_TEST_CHECK(timer != 0);
    QIQI_TEST_CHECK(::SendMessageW(window, WM_SYSCOMMAND, command | 1u, 0) == 0);
    QIQI_TEST_CHECK(!::KillTimer(nullptr, timer) && ::IsWindowEnabled(window));
}

void TestWindow(const std::filesystem::path& table) {
    const test::ConfigTestEnvironment environment;
    QIQI_TEST_CHECK(HasConfigRegistrySubKeyOverride() &&
        std::wstring_view(GetActiveConfigRegistrySubKey()) != kDefaultConfigRegSubKey);
    const auto& root = environment.AppDataDirectory();
    const auto private_table = root / L"build" / L"x64" / L"data" / L"wubisplit.tsv";
    QIQI_TEST_CHECK(std::filesystem::create_directories(private_table.parent_path()));
    QIQI_TEST_CHECK(std::filesystem::copy_file(table, private_table));
    const auto cache = root / L"QiQiIME" / L"stroke-data" / kOutlineRevision;
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"三.json", codec::AsByteSpan(kOutline)) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"一.json", codec::AsByteSpan(kSingleStrokeOutline)) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"鼎.json", codec::AsByteSpan(kOutline)) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"藏.json", codec::AsByteSpan(kOutline)) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"不.json", codec::AsByteSpan(kOutline)) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"丽.json", codec::AsByteSpan(kOutline)) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"上.json", codec::AsByteSpan(kOutline)) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"丁.json", codec::AsByteSpan(kSingleStrokeOutline)) == S_OK);
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(cache / L"七.json", codec::AsByteSpan(kSingleStrokeOutline)) == S_OK);
    const auto draft = root / L"data" / L"wubi-stroke-draft.json";
    QiQiConfig config;
    config.ui_language = UiLanguage::ZhCn;
    QIQI_TEST_CHECK(SaveConfigToRegistry(config));
    TestStartupResume(private_table, cache, draft);
    Document seed;
    QIQI_TEST_CHECK(seed.OpenTable(private_table) && seed.SetGlyphFolder(cache));
    const auto san = seed.Select(L"三");
    QIQI_TEST_CHECK(san && seed.Toggle(*san, 0, 3) && seed.Export(draft));
    const UINT_PTR timer = ::SetTimer(nullptr, 0, 10, [](HWND, UINT, UINT_PTR id, DWORD) noexcept {
        QIQI_TEST_CHECK(::KillTimer(nullptr, id));
        const HWND window = test::FindThreadWindowByClass(L"QiQiIMEWubiAnnotator");
        QIQI_TEST_CHECK(window);
        const auto chinese_menu = CheckAboutSystemMenu(window, L"关于...");
        WaitForEnabled(window, kClear);
        QIQI_TEST_CHECK(test::ControlText(window) == L"字根标注工具");
        const HWND root_title = ::GetDlgItem(window, kRootTitle);
        QIQI_TEST_CHECK(test::ControlText(root_title) == L"字根分组");
        const HWND draft_name = ::GetDlgItem(window, kDraftName);
        QIQI_TEST_CHECK(test::ControlText(draft_name) == L"草稿：wubi-stroke-draft.json");
        const HWND add = ::GetDlgItem(window, kAddUnmarked);
        QIQI_TEST_CHECK(::IsWindowEnabled(add) && test::ControlText(add) == L"添加未标注字");
        const HWND progress = ::GetDlgItem(window, kProgress);
        CheckProgress(window, L"未标注 6762  ·  部分标注 1  ·  标注完整 0  ·  总计 6763");
        ClickButton(window, kClear);
        QIQI_TEST_CHECK(test::ControlText(window) == L"字根标注工具 *");
        const HWND query = ::GetDlgItem(window, 103);
        SelectAnnotationFilter(window, 0);
        QIQI_TEST_CHECK(::SetWindowTextW(query, L"local filter"));
        QiQiConfig english;
        english.ui_language = UiLanguage::EnUs;
        QIQI_TEST_CHECK(SaveConfigToRegistry(english));
        const auto revision = QueryRegistryConfigSequence();
        std::ignore = ::SendMessageW(window, WM_SETTINGCHANGE, 0, 0);
        QIQI_TEST_CHECK(test::ControlText(window) == L"glyph annotator *");
        QIQI_TEST_CHECK(test::ControlText(root_title) == L"Wubi root groups");
        QIQI_TEST_CHECK(test::ControlText(::GetDlgItem(window, 101)) == L"Import draft...");
        QIQI_TEST_CHECK(test::ControlText(::GetDlgItem(window, kRecover)) == L"Recover draft copy...");
        QIQI_TEST_CHECK(test::ControlText(add) == L"Add unmarked");
        QIQI_TEST_CHECK(test::ControlText(draft_name) == L"Draft: wubi-stroke-draft.json");
        const auto english_menu = CheckAboutSystemMenu(window, L"&About...");
        QIQI_TEST_CHECK(english_menu.count == chinese_menu.count && english_menu.command == chinese_menu.command);
        TestAboutSystemCommand(window, english_menu.command);
        QIQI_TEST_CHECK(test::ControlText(query) == L"local filter");
        QIQI_TEST_CHECK(QueryRegistryConfigSequence() == revision);
        constexpr std::wstring_view empty_progress = L"Unmarked 6763  ·  Partial 0  ·  Complete 0  ·  Total 6763";
        CheckProgress(window, empty_progress);
        TestRecentStroke(window, query);
        const auto marked_progress = test::ControlText(progress);
        QIQI_TEST_CHECK(marked_progress == L"Unmarked 6762  ·  Partial 0  ·  Complete 1  ·  Total 6763");
        TestCoverageFilters(window, query);
        TestAddUnmarked(window, query);
        QIQI_TEST_CHECK(test::ControlText(progress) == marked_progress);
        SelectAnnotationFilter(window, 0);
        QIQI_TEST_CHECK(::SetWindowTextW(query, L"三"));
        WaitForEnabled(window, kClear);
        ClickButton(window, kClear);
        QIQI_TEST_CHECK(test::ControlText(progress) == empty_progress);
        TestRootGroups(window, query);
        TestRootGroupScroll(window, query);
        TestRootGroupColors(window, query);
        TestTwoRootReflow(window, query);
        TestUnsavedDraftTitle(window);
        // Destroy directly to avoid the unsaved draft prompt.
        QIQI_TEST_CHECK(::DestroyWindow(window));
    });
    QIQI_TEST_CHECK(timer != 0);
    const auto cleanup = gsl::finally([timer]() noexcept { std::ignore = ::KillTimer(nullptr, timer); });
    QIQI_TEST_CHECK(RunAnnotator(::GetModuleHandleW(nullptr), SW_HIDE, private_table) == 0);
}

void TestDraftRecovery(const std::filesystem::path& table, const std::filesystem::path& folder,
    const std::filesystem::path& source, const std::filesystem::path& copy, std::string_view fixture) {
    using Json = nlohmann::json;
    Document live;
    QIQI_TEST_CHECK(live.OpenTable(table) && live.SetGlyphFolder(folder));
    const auto ding = live.Select(L"鼎");
    const auto you = live.Select(L"优");
    QIQI_TEST_CHECK(ding && you && live.Toggle(*ding, 1, 3) && live.Toggle(*you, 2, 2));
    const auto original_worklist = live.Worklist();

    auto draft = Json::parse(fixture);
    draft["characters"] = {"三", "在", "鼎", "优"};
    auto old_roots = draft.at("entries").at(0);
    old_roots["rootOrder"] = "一:G";
    old_roots["positions"] = "-";
    old_roots["rootStrokes"] = Groups{{1}};
    auto old_outline = draft.at("entries").at(1);
    old_outline["outlineSha256"] = std::string(64, '0');
    old_outline["rootStrokes"].at(0) = {4};
    Groups marks(ding->split.roots.size());
    marks.front() = {5, 1};
    const Json compatible{{"character", "鼎"}, {"outlineSha256", ding->glyph->fingerprint},
        {"rootOrder", WideToUtf8(ding->split.text.roots)}, {"positions", WideToUtf8(ding->split.text.taken_positions)},
        {"rootStrokes", marks}};
    draft["entries"] = Json::array({old_roots, compatible, old_outline});
    const auto original = draft.dump();
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(source, codec::AsByteSpan(original)) == S_OK);
    QIQI_TEST_CHECK(!live.Import(source));
    const auto recovered = live.Recover(source);
    QIQI_TEST_CHECK(recovered && recovered->stale_characters == (std::vector<std::wstring>{L"三", L"优"}));
    QIQI_TEST_CHECK(live.Worklist() == original_worklist && live.Marks(*you) == (Groups{{}, {}, {2}}) &&
        live.Marks(*ding) == (Groups{{}, {3}, {}, {}}));
    QIQI_TEST_CHECK(!recovered->Save(source) && recovered->Save(copy) && !recovered->Save(copy));
    std::string saved;
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(source, saved) == S_OK && saved == original);
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(copy, saved) == S_OK);
    auto expected = draft;
    expected["entries"] = Json::array({compatible});
    QIQI_TEST_CHECK(Json::parse(saved) == expected);
    Document reopened;
    QIQI_TEST_CHECK(reopened.OpenTable(table) && reopened.SetGlyphFolder(folder));
    const auto next = reopened.Import(copy);
    QIQI_TEST_CHECK(next && *next == L"三" && reopened.Worklist() == (std::vector<std::wstring>{L"三", L"在", L"鼎", L"优"}));
    QIQI_TEST_CHECK(reopened.HasMarks(L"鼎") && !reopened.HasMarks(L"三") && !reopened.HasMarks(L"优"));

    std::stop_source stop_before_commit;
    const auto cancelled = live.Import(copy, stop_before_commit.get_token(), [&](LoadProgress update) {
        if (update.checked_entries == update.total_entries) std::ignore = stop_before_commit.request_stop();
    });
    QIQI_TEST_CHECK(!cancelled && cancelled.error().code == HRESULT_FROM_WIN32(ERROR_CANCELLED));
    QIQI_TEST_CHECK(live.Worklist() == original_worklist && live.Marks(*ding) == (Groups{{}, {3}, {}, {}}));

    const auto recover_entries = [&](const Json& entries) {
        draft["entries"] = entries;
        const auto text = draft.dump();
        QIQI_TEST_CHECK(WriteFileAtomicallyResult(source, codec::AsByteSpan(text)) == S_OK);
        return live.Recover(source);
    };
    auto invalid = old_roots;
    invalid["rootStrokes"] = Groups{{1, 1}};
    QIQI_TEST_CHECK(!recover_entries(Json::array({compatible, invalid})));
    invalid["rootStrokes"] = Groups{{4}};
    QIQI_TEST_CHECK(!recover_entries(Json::array({compatible, invalid})));
    invalid["rootStrokes"] = Groups{{1}};
    invalid["outlineSha256"] = "invalid";
    QIQI_TEST_CHECK(!recover_entries(Json::array({compatible, invalid})));
    QIQI_TEST_CHECK(!recover_entries(Json::array({compatible, old_roots, old_roots})));
    old_roots["character"] = "在";
    const auto missing = recover_entries(Json::array({compatible, old_roots}));
    QIQI_TEST_CHECK(!missing && missing.error().character == L"在" &&
        missing.error().code == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
}

void TestDraft(const std::filesystem::path& table) {
    const auto folder = std::filesystem::temp_directory_path() /
        std::format(L"qiqi-wubi-annotator-{}-{}", ::GetCurrentProcessId(), ::GetTickCount64());
    QIQI_TEST_CHECK(std::filesystem::create_directory(folder));
    const auto you_file = folder / L"优.json";
    const auto san_file = folder / L"三.json";
    const auto ding_file = folder / L"鼎.json";
    const auto draft_file = folder / L"roundtrip.json";
    const auto bad_file = folder / L"bad.json";
    const auto recovered_file = folder / L"recovered.json";
    const auto cleanup = gsl::finally([&]() noexcept {
        std::error_code error;
        for (const auto& file : {you_file, san_file, ding_file, draft_file, bad_file, recovered_file, folder}) {
            std::ignore = std::filesystem::remove(file, error);
            QIQI_TEST_CHECK_CLEANUP(!error);
        }
    });
    for (const auto& path : {you_file, san_file}) {
        QIQI_TEST_CHECK(WriteFileAtomicallyResult(path, codec::AsByteSpan(kOutline)) == S_OK);
    }
    const auto ding_outline = nlohmann::json{{"strokes", std::vector<std::string>(5, "M1 1 H20 V3 H1 Z")}}.dump();
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(ding_file, codec::AsByteSpan(ding_outline)) == S_OK);

    Document document;
    QIQI_TEST_CHECK(document.OpenTable(table) && document.SetGlyphFolder(folder));
    const auto matches = document.Filter(L"优，三 优 x 在");
    QIQI_TEST_CHECK(matches && *matches == (std::vector<std::wstring>{L"优", L"三", L"在"}));
    const auto you = document.Select(L"优");
    const auto san = document.Select(L"三");
    QIQI_TEST_CHECK(you && san && you->split.text.identifier_key == L'N');
    QIQI_TEST_CHECK(document.Toggle(*you, 0, 1));
    QIQI_TEST_CHECK(document.Toggle(*you, 1, 1));
    QIQI_TEST_CHECK(!document.Toggle(*you, 1, 1));
    QIQI_TEST_CHECK(document.Toggle(*you, 1, 1));
    QIQI_TEST_CHECK(document.Toggle(*you, 1, 3));
    QIQI_TEST_CHECK(document.Toggle(*san, 0, 1));
    QIQI_TEST_CHECK(document.Marks(*you) == (Groups{{}, {1, 3}, {}}));
    const auto first_batch = document.AppendUnmarked(20);
    const auto second_batch = document.AppendUnmarked(20);
    QIQI_TEST_CHECK(first_batch.size() == 20 && first_batch.front() == L"一" && second_batch.size() == 20);
    const auto& names = document.Worklist();
    QIQI_TEST_CHECK(names.size() == 43 && std::ranges::equal(names | std::views::take(3), *matches));
    QIQI_TEST_CHECK(std::set(names.begin(), names.end()).size() == names.size());
    QIQI_TEST_CHECK(document.Export(draft_file));
    std::string bytes;
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(draft_file, bytes) == S_OK);
    const auto characters = bytes.find("\n  \"characters\": [\"优\", \"三\", \"在\", ");
    const auto entries = bytes.find("\n  \"entries\": [\n    {");
    QIQI_TEST_CHECK(characters != std::string::npos && entries != std::string::npos &&
        bytes.find('\n', characters + 1) == entries);
    TestDraftRecovery(table, folder, bad_file, recovered_file, bytes);

    Document restored;
    QIQI_TEST_CHECK(restored.OpenTable(table));
    restored.SetOnlineCache(folder / L"uncached");
    std::vector<LoadProgress> progress;
    std::stop_source stop_download;
    const auto interrupted = restored.Import(draft_file, stop_download.get_token(), [&](LoadProgress update) {
        progress.push_back(update);
        // Stop at the cache miss before the test can make a network request.
        if (update.downloading_outline) std::ignore = stop_download.request_stop();
    });
    QIQI_TEST_CHECK(!interrupted && interrupted.error().code == HRESULT_FROM_WIN32(ERROR_CANCELLED));
    QIQI_TEST_CHECK((progress == std::vector<LoadProgress>{{0, 2}, {0, 2, true}}));
    QIQI_TEST_CHECK(restored.Worklist().empty());

    restored.SetOnlineCache(folder);
    progress.clear();
    const auto selected = restored.Import(draft_file, {}, [&](LoadProgress update) { progress.push_back(update); });
    QIQI_TEST_CHECK((progress == std::vector<LoadProgress>{{0, 2}, {1, 2}, {2, 2}}));
    QIQI_TEST_CHECK(selected && *selected == L"在" && restored.Worklist() == document.Worklist());
    const auto imported_counts = restored.CountByStatus();
    QIQI_TEST_CHECK(imported_counts.partial == 2 && imported_counts.complete == 0 &&
        imported_counts.unmarked == restored.CharacterCount() - 2);
    const auto coverage = restored.Coverage(L"优");
    QIQI_TEST_CHECK(coverage.status == AnnotationStatus::Partial &&
        coverage.missing_roots.count() == 2 && coverage.missing_roots.test(0) && coverage.missing_roots.test(2) &&
        coverage.missing_strokes.count() == 1 && coverage.missing_strokes.test(1));
    const auto restored_you = restored.Select(L"优");
    QIQI_TEST_CHECK(restored_you && restored.Marks(*restored_you) == document.Marks(*you));
    std::stop_source stopped;
    std::ignore = stopped.request_stop();
    const auto cancelled = restored.Select(L"在", stopped.get_token());
    QIQI_TEST_CHECK(!cancelled && cancelled.error().code == HRESULT_FROM_WIN32(ERROR_CANCELLED));
    auto invalid = nlohmann::json::parse(bytes);
    invalid["entries"].at(0)["rootStrokes"] = nlohmann::json::array();
    QIQI_TEST_CHECK(WriteFileAtomicallyResult(bad_file, codec::AsByteSpan(invalid.dump())) == S_OK);
    QIQI_TEST_CHECK(!restored.Import(bad_file) && restored.Marks(*restored_you) == document.Marks(*you));
    restored.Clear(*restored_you);
    QIQI_TEST_CHECK(!restored.HasMarks(L"优") && restored.HasMarks(L"三"));
    const auto conflict = restored.Import(draft_file);
    QIQI_TEST_CHECK(!conflict && conflict.error().code == kDraftImportConflict &&
        conflict.error().character == L"优" && !restored.HasMarks(L"优"));
    QIQI_TEST_CHECK(restored.Import(draft_file, {}, {}, DraftImportConflicts::Overwrite) && restored.HasMarks(L"优"));
    restored.Clear(*restored_you);
    QIQI_TEST_CHECK(restored.CountByStatus().partial == 1);
    QIQI_TEST_CHECK(restored.Export(draft_file));
    QIQI_TEST_CHECK(ReadFileToUtf8StringResult(draft_file, bytes) == S_OK);
    const auto cleared = nlohmann::json::parse(bytes);
    QIQI_TEST_CHECK(cleared.at("entries").at(0).at("rootStrokes").get<Groups>() == Groups(3));

    const size_t before_last = restored.CharacterCount() - restored.Worklist().size() - 1;
    QIQI_TEST_CHECK(restored.AppendUnmarked(before_last).size() == before_last);
    QIQI_TEST_CHECK(restored.AppendUnmarked(20).size() == 1 && restored.AppendUnmarked(20).empty());

    const auto ding = restored.Select(L"鼎");
    QIQI_TEST_CHECK(ding && ding->split.text.selected_roots_only && ding->split.roots.size() == 4);
    for (size_t i = 0; i < ding->split.roots.size(); ++i) {
        QIQI_TEST_CHECK(restored.Toggle(*ding, i, gsl::narrow_cast<unsigned>(i + 1)));
    }
    QIQI_TEST_CHECK(restored.Coverage(L"鼎").status == AnnotationStatus::Complete);
    const auto final_counts = restored.CountByStatus();
    QIQI_TEST_CHECK(final_counts.partial == 1 && final_counts.complete == 1 &&
        final_counts.unmarked == restored.CharacterCount() - 2);
}

void CheckLocalData(ID2D1Factory& factory, const std::filesystem::path& table,
    const std::filesystem::path& folder, std::span<wchar_t* const> drafts) {
    size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != L".json") continue;
        const auto character = entry.path().stem().wstring();
        std::string bytes;
        QIQI_TEST_CHECK(ReadFileToUtf8StringResult(entry.path(), bytes) == S_OK);
        const auto glyph = ParseGlyph(bytes, character);
        if (!glyph) std::wcerr << L"Invalid local outline: " << character << L'\n';
        QIQI_TEST_CHECK(glyph);
        for (const auto& stroke : glyph->paths) {
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> geometry;
            QIQI_TEST_CHECK(CreateStrokeGeometry(factory, stroke, geometry) == S_OK);
            float length = 0;
            QIQI_TEST_CHECK(geometry->ComputeLength(nullptr, &length) == S_OK && length > 0);
        }
        ++count;
    }
    QIQI_TEST_CHECK(count == 6763);
    std::cout << "Validated " << count << " local outlines.\n";
    Document document;
    QIQI_TEST_CHECK(document.OpenTable(table) && document.SetGlyphFolder(folder));
    for (const wchar_t* file : drafts) {
        const auto start = std::chrono::steady_clock::now();
        const auto imported = document.Import(file);
        if (!imported) std::wcerr << imported.error().en << L" " << imported.error().character << L'\n';
        QIQI_TEST_CHECK(imported);
        std::cout << "Imported draft: " <<
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << " ms.\n";
    }
}

} // namespace

int wmain(int argc, wchar_t** argv) try {
    QIQI_TEST_CHECK(argc >= 2 && argv);
    const std::span<wchar_t*> args(argv, gsl::narrow_cast<size_t>(argc));
    const std::filesystem::path table(gsl::at(args, 1));
    QIQI_TEST_CHECK(log::ProviderId() == kGuidWubiAnnotatorEtwProvider);
    const auto factory = MakeFactory();
    TestStrokeGeometry(*factory.Get());
    TestStrokeHitTesting();
    TestCanvasDrawing();
    TestDraft(table);
    const auto events = test::CaptureLogEvents([&](TRACEHANDLE session) {
        test::SetLogCaptureFilter(session, TRACE_LEVEL_VERBOSE, log::Keyword::All);
        QIQI_TEST_CHECK(!log::MetricsEnabled());
        TestWindow(table);
    });
    const auto recorded = [&](std::string_view prefix, log::Keyword keyword, UCHAR level) {
        return std::ranges::any_of(events, [&](const test::LogEvent& event) {
            return event.level == level && event.keyword == std::to_underlying(keyword) && event.message.starts_with(prefix);
        });
    };
    QIQI_TEST_CHECK(recorded("Wubi annotator started (version=", log::Keyword::Lifecycle, 4));
    QIQI_TEST_CHECK(recorded("Wubi annotator imported draft (worklist=", log::Keyword::UI, 4));
    QIQI_TEST_CHECK(recorded("Wubi annotator exported draft (worklist=", log::Keyword::UI, 4));
    QIQI_TEST_CHECK(recorded("Wubi annotator export draft failed (hr=0x80070057)", log::Keyword::UI, 3));
    QIQI_TEST_CHECK(std::ranges::none_of(events, [](const test::LogEvent& event) {
        return event.message.contains("title-test.json") || event.message.contains("wubi-stroke-draft.json") ||
            event.message.contains("local filter") || event.message.contains("三");
    }));
    if (args.size() > 2) CheckLocalData(*factory.Get(), table, gsl::at(args, 2), args.subspan(3));
    std::cout << "[PASS] Native Wubi outline and draft tests.\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "[FAIL] " << error.what() << '\n';
    return 1;
}
