// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/tsf/trace.h"
#include "common/support.h"
#include "common/support/guids.h"
#include "common/support/i18n.h"
#include "common/support/comobj.h"
#include "common/ui/dpi.h"
#include "common/ui/controls.h"
#include "ime/comp/presentation.h"
#include "ime/tsf/mocks.h"
#include "ime/ui/automation.h"
#include "ime/ui/candlayout.h"
#include "ime/ui/candobj.h"
#include "ime/ui/paint.h"

#include <windows.h>
#include <commctrl.h>
#include <oleauto.h>
#include <wrl/client.h>
#include <gsl/gsl>
#include <algorithm>
#include <array>
#include <initializer_list>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ime/ui/candidate.h"

namespace qiqi::test {

bool WaitForCandidateWindow(const CandidateUI& ui) {
    const HWND window = ui.WindowHandle();
    if (!window) return false;
    return PumpThreadMessagesUntil([&] {
        return ui.WindowHandle() == window && ::IsWindowVisible(window);
    }, 2000, window);
}

} // namespace qiqi::test

namespace qiqi::test::candidate_cases {

using Microsoft::WRL::ComPtr;

namespace {

class MockFrameworkInputPane final
    : public ComObjectBase<MockFrameworkInputPane, IFrameworkInputPane> {
public:
    MockFrameworkInputPane() = default;

    STDMETHODIMP Advise(IUnknown*, IFrameworkInputPaneHandler*, DWORD*) noexcept override {
        ++advise_calls;
        return E_NOTIMPL;
    }

    STDMETHODIMP AdviseWithHWND(
        HWND, IFrameworkInputPaneHandler*, DWORD*) noexcept override {
        ++advise_calls;
        return E_NOTIMPL;
    }

    STDMETHODIMP Unadvise(DWORD) noexcept override {
        ++unadvise_calls;
        return E_NOTIMPL;
    }

    STDMETHODIMP Location(RECT* location) noexcept override {
        if (!location) return E_POINTER;
        ++location_calls;
        if (auto* ui = std::exchange(hide_during_read, nullptr)) {
            std::ignore = ui->Show(FALSE);
        }
        if (FAILED(location_result)) return location_result;
        *location = current_location;
        return S_OK;
    }

    HRESULT location_result = S_OK;
    RECT current_location{};
    CandidateUI* hide_during_read = nullptr;
    size_t advise_calls = 0;
    size_t unadvise_calls = 0;
    size_t location_calls = 0;

private:
    friend ComObjectBase;
    ~MockFrameworkInputPane() noexcept = default;
};

void CheckRectOutsideCandidateOcclusion(const RECT& window, const RECT& occlusion) {
    RECT overlap{};
    QIQI_TEST_CHECK(!::IntersectRect(&overlap, &window, &occlusion));
}

} // namespace

void TestCandidateHostOwnership() {
    const TsfTestCaseTrace trace(__func__);
    QIQI_TEST_CHECK(detail::ShouldRetryCandidatePopupWithoutOwner(
        true, true, true, ERROR_ACCESS_DENIED));
    QIQI_TEST_CHECK(!detail::ShouldRetryCandidatePopupWithoutOwner(
        false, true, true, ERROR_ACCESS_DENIED));
    QIQI_TEST_CHECK(!detail::ShouldRetryCandidatePopupWithoutOwner(
        true, false, true, ERROR_ACCESS_DENIED));
    QIQI_TEST_CHECK(!detail::ShouldRetryCandidatePopupWithoutOwner(
        true, true, false, ERROR_ACCESS_DENIED));
    QIQI_TEST_CHECK(!detail::ShouldRetryCandidatePopupWithoutOwner(
        true, true, true, ERROR_INVALID_PARAMETER));
    ScopedWindow first(::CreateWindowExW(
        WS_EX_TOPMOST, L"STATIC", L"", WS_POPUP, 100, 100, 600, 400,
        nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
    const ScopedWindow second(::CreateWindowExW(
        WS_EX_TOPMOST, L"STATIC", L"", WS_POPUP, 200, 200, 600, 400,
        nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
    const ScopedWindow edit(::CreateWindowExW(
        0, L"EDIT", L"", WS_CHILD, 0, 0, 100, 24, first.Get(), nullptr, ::GetModuleHandleW(nullptr), nullptr));
    QIQI_TEST_CHECK(first && second && edit);
    const auto* const focus = ::GetFocus();
    const auto pane = MakeComObject<MockFrameworkInputPane>();
    const auto ui = MakeComObject<CandidateUI>(::GetModuleHandleW(nullptr));
    ui->SetInputPaneProviderForTest(pane);
    ui->SetCandidates(L"ab", {L"one", L"two"}, 5, 0, 1);
    ui->SetUiElementId(77);
    const RECT caret{100, 100, 102, 124};
    ui->MoveWindowTo(caret, edit.Get());
    std::ignore = ui->Show(TRUE);
    QIQI_TEST_CHECK(WaitForCandidateWindow(*ui.Get()));
    QIQI_TEST_CHECK(::GetWindow(ui->WindowHandle(), GW_OWNER) == first.Get());
    ui->MoveWindowTo(caret, second.Get());
    QIQI_TEST_CHECK(ui->WindowHandle() && ::GetWindow(ui->WindowHandle(), GW_OWNER) == second.Get());
    QIQI_TEST_CHECK(WaitForCandidateWindow(*ui.Get()) && ::GetFocus() == focus);
    UINT selection = 0;
    QIQI_TEST_CHECK(ui->GetSelection(&selection) == S_OK && selection == 1 && ui->UiElementId() == 77);
    QIQI_TEST_CHECK(::SetWindowPos(second.Get(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE));
    bool above_owner = false;
    for (HWND window = ::GetWindow(second.Get(), GW_HWNDPREV); window; window = ::GetWindow(window, GW_HWNDPREV)) {
        if (window == ui->WindowHandle()) {
            above_owner = true;
            break;
        }
    }
    QIQI_TEST_CHECK(above_owner);
    ui->MoveWindowTo(caret);
    QIQI_TEST_CHECK(ui->WindowHandle() && !::GetWindow(ui->WindowHandle(), GW_OWNER));
    QIQI_TEST_CHECK(ui->Show(FALSE) == S_OK);
    ui->MoveWindowTo(caret, first.Get());
    BOOL shown = TRUE;
    QIQI_TEST_CHECK(ui->IsShown(&shown) == S_OK && !shown && !ui->WindowHandle());
    std::ignore = ui->Show(TRUE);
    QIQI_TEST_CHECK(WaitForCandidateWindow(*ui.Get()));
    QIQI_TEST_CHECK(::GetWindow(ui->WindowHandle(), GW_OWNER) == first.Get());
    first.Reset();
    QIQI_TEST_CHECK(!ui->WindowHandle() && ui->IsShown(&shown) == S_OK && !shown);
    ui->MoveWindowTo(caret, second.Get());
    std::ignore = ui->Show(TRUE);
    QIQI_TEST_CHECK(WaitForCandidateWindow(*ui.Get()));
    QIQI_TEST_CHECK(::GetWindow(ui->WindowHandle(), GW_OWNER) == second.Get());
    QIQI_TEST_CHECK(ui->DestroyPopupWindow() && ::IsWindow(second.Get()) && ::GetFocus() == focus);

    const auto owned = MakeComObject<CandidateUI>(::GetModuleHandleW(nullptr));
    owned->SetInputPaneProviderForTest(pane);
    owned->SetCandidates(L"ab", {L"one", L"two"}, 5, 0, 0);
    owned->MoveWindowTo(caret, nullptr, true);
    BOOL owned_shown = TRUE;
    QIQI_TEST_CHECK(owned->Show(TRUE) == S_FALSE && !owned->WindowHandle());
    QIQI_TEST_CHECK(owned->IsShown(&owned_shown) == S_OK && !owned_shown);

    const ScopedWindow retry_owner(::CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP, 300, 300, 300, 200,
        nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr));
    QIQI_TEST_CHECK(retry_owner);
    owned->MoveWindowTo(caret, retry_owner.Get(), true);
    QIQI_TEST_CHECK(WaitForCandidateWindow(*owned.Get()) &&
                    ::GetWindow(owned->WindowHandle(), GW_OWNER) == retry_owner.Get());

    const HWND stale_owner = retry_owner.Get();
    ::DestroyWindow(stale_owner);
    QIQI_TEST_CHECK(!::IsWindow(stale_owner) && !owned->WindowHandle());
    owned->MoveWindowTo(caret, stale_owner, true);
    QIQI_TEST_CHECK(!owned->WindowHandle() && owned->IsShown(&owned_shown) == S_OK && !owned_shown);
    owned->MoveWindowTo(caret, second.Get(), true);
    QIQI_TEST_CHECK(WaitForCandidateWindow(*owned.Get()) &&
                    ::GetWindow(owned->WindowHandle(), GW_OWNER) == second.Get());
}

void TestCandidateInputPaneAvoidance() {
    const TsfTestCaseTrace trace(__func__);
    constexpr RECT work{0, 0, 800, 600};
    constexpr RECT docked{0, 400, 800, 600};
    const auto normal =
        detail::SubtractCandidateOcclusion(work, std::nullopt);
    QIQI_TEST_CHECK(normal.count == 1 &&
        ::EqualRect(&gsl::at(normal.areas, 0), &work));
    const auto docked_regions =
        detail::SubtractCandidateOcclusion(
            work, std::optional<RECT>{docked});
    QIQI_TEST_CHECK(docked_regions.count == 1);
    constexpr RECT expected_docked_region{0, 0, 800, 400};
    QIQI_TEST_CHECK(
        ::EqualRect(
            &gsl::at(docked_regions.areas, 0),
            &expected_docked_region));
    constexpr RECT floating{300, 180, 560, 460};
    const auto floating_regions =
        detail::SubtractCandidateOcclusion(
            work, std::optional<RECT>{floating});
    QIQI_TEST_CHECK(floating_regions.count == 4);
    for (size_t index = 0;
         index < floating_regions.count;
         ++index) {
        const RECT& region =
            gsl::at(floating_regions.areas, index);
        QIQI_TEST_CHECK(
            detail::HasCandidateLayoutArea(region));
        CheckRectOutsideCandidateOcclusion(
            region, floating);
    }
    const auto covered =
        detail::SubtractCandidateOcclusion(
            work, std::optional<RECT>{work});
    QIQI_TEST_CHECK(covered.count == 0);
    constexpr RECT outside{900, 0, 1000, 100};
    const auto unaffected =
        detail::SubtractCandidateOcclusion(
            work, std::optional<RECT>{outside});
    QIQI_TEST_CHECK(unaffected.count == 1 &&
        ::EqualRect(
            &gsl::at(unaffected.areas, 0), &work));
    constexpr RECT negative_work{
        -1600, -900, -800, -100};
    constexpr RECT negative_occlusion{
        -1600, -300, -800, -100};
    const auto negative =
        detail::SubtractCandidateOcclusion(
            negative_work,
            std::optional<RECT>{negative_occlusion});
    QIQI_TEST_CHECK(negative.count == 1);
    constexpr RECT expected_negative{
        -1600, -900, -800, -300};
    QIQI_TEST_CHECK(
        ::EqualRect(
            &gsl::at(negative.areas, 0),
            &expected_negative));
    constexpr RECT caret{300, 360, 302, 380};
    const auto selected =
        detail::SelectCandidateLayoutRegion(
            docked_regions, caret, 360, 64, 4);
    QIQI_TEST_CHECK(selected.valid &&
        ::EqualRect(
            &selected.area,
            &expected_docked_region));
    const POINT positioned =
        detail::PositionCandidateInLayoutRegion(
            selected.area, caret, 360, 64, 4);
    QIQI_TEST_CHECK(positioned.y == 292);

    const std::optional<MonitorMetrics>
        previous_monitor =
            detail::MonitorMetricsOverrideStorage();
    const auto restore_monitor =
        gsl::finally([&]() noexcept {
            SetMonitorMetricsOverrideForTest(
                previous_monitor);
        });
    SetMonitorMetricsOverrideForTest(
        MonitorMetrics{work, 96});
    const ScopedWindow host(::CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP,
        0, 0, 800, 600, nullptr, nullptr,
        ::GetModuleHandleW(nullptr), nullptr));
    const ScopedWindow replacement(::CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP,
        0, 0, 800, 600, nullptr, nullptr,
        ::GetModuleHandleW(nullptr), nullptr));
    QIQI_TEST_CHECK(host && replacement);
    const auto pane =
        MakeComObject<MockFrameworkInputPane>();
    pane->current_location = docked;
    const auto ui =
        MakeComObject<CandidateUI>(
            ::GetModuleHandleW(nullptr));
    ui->SetInputPaneProviderForTest(pane);
    ui->SetCandidates(
        L"abcd",
        {L"one", L"two", L"three"},
        5, 0, 0);
    const auto sample = [&] {
        const size_t reads = pane->location_calls;
        QIQI_TEST_CHECK(PumpThreadMessagesUntil([&] { return pane->location_calls > reads; }, 2000));
    };
    const auto rect = [&] {
        RECT candidate{};
        QIQI_TEST_CHECK(::GetWindowRect(ui->WindowHandle(), &candidate));
        return candidate;
    };
    ui->MoveWindowTo(caret, host.Get(), true);
    QIQI_TEST_CHECK(ui->Show(TRUE) == S_FALSE && ui->WindowHandle() &&
                    !::IsWindowVisible(ui->WindowHandle()) && pane->location_calls == 0);
    sample();
    QIQI_TEST_CHECK(::IsWindowVisible(ui->WindowHandle()));
    RECT candidate = rect();
    CheckRectOutsideCandidateOcclusion(candidate, docked);
    QIQI_TEST_CHECK(candidate.top == 292);
    pane->location_result = RPC_E_CANTCALLOUT_ININPUTSYNCCALL;
    pane->current_location = {};
    sample();
    const RECT after_failure = rect();
    QIQI_TEST_CHECK(::EqualRect(&candidate, &after_failure));
    pane->location_result = S_OK;
    pane->current_location = RECT{600, 500, 500, 400};
    sample();
    const RECT after_invalid = rect();
    QIQI_TEST_CHECK(::EqualRect(&candidate, &after_invalid));

    pane->current_location = {};
    sample();
    candidate = rect();
    QIQI_TEST_CHECK(candidate.top == 384 && candidate.bottom <= work.bottom);

    pane->current_location = floating;
    sample();
    CheckRectOutsideCandidateOcclusion(rect(), floating);

    SetMonitorMetricsOverrideForTest(MonitorMetrics{work, 144});
    ui->MoveWindowTo(caret, host.Get(), true);
    candidate = rect();
    CheckRectOutsideCandidateOcclusion(candidate, floating);
    QIQI_TEST_CHECK(
        candidate.left >= work.left &&
        candidate.top >= work.top &&
        candidate.right <= work.right &&
        candidate.bottom <= work.bottom);
    SetMonitorMetricsOverrideForTest(MonitorMetrics{work, 96});
    pane->current_location = work;
    sample();
    BOOL shown = TRUE;
    QIQI_TEST_CHECK(ui->IsShown(&shown) == S_OK && !shown && ui->WindowHandle() &&
                    !::IsWindowVisible(ui->WindowHandle()));
    pane->current_location = {};
    sample();
    QIQI_TEST_CHECK(::IsWindowVisible(ui->WindowHandle()));

    ui->MoveWindowTo(caret, replacement.Get(), true);
    QIQI_TEST_CHECK(::GetWindow(ui->WindowHandle(), GW_OWNER) == replacement.Get());
    sample();
    QIQI_TEST_CHECK(::IsWindowVisible(ui->WindowHandle()));
    pane->current_location = work;
    pane->hide_during_read = ui.Get();
    sample();
    QIQI_TEST_CHECK(ui->IsShown(&shown) == S_OK && !shown && !::IsWindowVisible(ui->WindowHandle()));
    pane->location_result = E_ACCESSDENIED;
    std::ignore = ui->Show(TRUE);
    sample();
    QIQI_TEST_CHECK(::IsWindowVisible(ui->WindowHandle()) && rect().top == 384);

    QIQI_TEST_CHECK(ui->Show(FALSE) == S_OK);
    std::ignore = ui->Show(TRUE);
    ui->SetPresentationEnabled(false);
    const size_t reads = pane->location_calls;
    QIQI_TEST_CHECK(!PumpThreadMessagesUntil([&] { return pane->location_calls != reads; }, 400));
    QIQI_TEST_CHECK(ui->DestroyPopupWindow() && pane->advise_calls == 0 && pane->unadvise_calls == 0);
}

void TestWubiDecompositionHintLayout() {
    const TsfTestCaseTrace trace(__func__);
    const auto previous_monitor = std::exchange(detail::MonitorMetricsOverrideStorage(),
        MonitorMetrics{RECT{0, 0, 1000, 800}, 96});
    const auto restore_monitor = gsl::finally([&]() noexcept {
        SetMonitorMetricsOverrideForTest(previous_monitor);
    });
    const auto ui = MakeComObject<CandidateUI>(::GetModuleHandleW(nullptr));
    ui->SetUiLanguage(UiLanguage::ZhCn);
    ui->SetLayout(CandidateLayout::Vertical);
    ui->SetShowWubiDecomposition(true);
    const std::vector<std::wstring> raw{L"器", L"㐂", L"明", L"器明", L"木", L"鼎"};
    const std::vector<std::wstring> display{L"器(kkdk)", L"㐂(cccc)", L"明(jeg)", L"器明(-)", L"木(-)", L"鼎(hndn)"};
    const auto candidates = [&](size_t page, size_t selected) {
        ui->SetCandidates(L"zqi", display, 2, page, selected, nullptr, &raw, true);
    };
    const auto hint = [&] {
        const auto items = ui->PaintItemsForTest();
        const auto item = std::ranges::find_if(items, [](const CandidatePaintItem& candidate) noexcept {
            return candidate.text.starts_with(L"五笔 86 拆字") || candidate.text.starts_with(L"Wubi 86 split");
        });
        return item == items.end() ? CandidatePaintItem{} : *item;
    };
    const auto unwrapped = [](std::wstring text) {
        std::erase(text, L'\n');
        return text;
    };
    candidates(0, 0);
    const auto vessel = hint();
    const auto label = unwrapped(vessel.text);
    QIQI_TEST_CHECK(label.contains(L"口 K + 口 K + 犬 D + 口 K + 口 K") &&
                    label.contains(L"全码 KKDK") && label.contains(L"取根 1,2,3,5") &&
                    !label.contains(L"简码"));
    QIQI_TEST_CHECK(vessel.rect.bottom > vessel.rect.top && vessel.rect.bottom <= ui->CandidateRect(0).top &&
                    vessel.rect.left >= 0 && vessel.rect.right <= ui->CurrentWidth());
    {
        QIQI_TEST_CHECK(ui->Show(TRUE) == S_OK);
        ComPtr<IRawElementProviderFragment> selected;
        ComPtr<IRawElementProviderFragment> other;
        QIQI_TEST_CHECK(ui->GetFocus(selected.GetAddressOf()) == S_OK && selected &&
                        ReadAutomationName(selected.Get()) == L"器");
        QIQI_TEST_CHECK(selected->Navigate(NavigateDirection_NextSibling, other.GetAddressOf()) == S_OK && other &&
                        ReadAutomationName(other.Get()) == L"㐂");
        QIQI_TEST_CHECK(ReadAutomationHelpText(selected.Get()).contains(L"全码 KKDK") &&
                        ReadAutomationHelpText(other.Get()).empty());
        ui->SetUiLanguage(UiLanguage::EnUs);
        QIQI_TEST_CHECK(ui->GetFocus(selected.ReleaseAndGetAddressOf()) == S_OK && selected);
        const auto english = ReadAutomationHelpText(selected.Get());
        QIQI_TEST_CHECK(english.starts_with(L"Wubi 86 split: 器") &&
                        english.contains(L"Full code KKDK") && english.contains(L"Used roots 1,2,3,5"));
        QIQI_TEST_CHECK(ui->Show(FALSE) == S_OK);
        ui->SetUiLanguage(UiLanguage::ZhCn);
    }
    candidates(0, 1);
    QIQI_TEST_CHECK(hint().text.empty());
    candidates(1, 0);
    QIQI_TEST_CHECK(hint().text.contains(L"简码 JE"));
    candidates(1, 1);
    QIQI_TEST_CHECK(hint().text.empty());
    candidates(2, 0);
    const auto key_name = unwrapped(hint().text);
    QIQI_TEST_CHECK(key_name.contains(L"木 S") && key_name.contains(L"全码 SSSS") &&
                    key_name.contains(L"连按 S 四次") && !key_name.contains(L"取根") &&
                    !key_name.contains(L"简码"));
    candidates(2, 1);
    const auto selected_roots = unwrapped(hint().text);
    QIQI_TEST_CHECK(selected_roots.contains(L"全码 HNDN") &&
                    selected_roots.contains(L"仅展示取码字根") && !selected_roots.contains(L"取根 "));
    ui->SetUiLanguage(UiLanguage::EnUs);
    const auto english_selected = unwrapped(hint().text);
    QIQI_TEST_CHECK(english_selected.contains(L"Selected roots only") && !english_selected.contains(L"Used roots"));
    ui->SetUiLanguage(UiLanguage::ZhCn);
    ui->SetCandidates(L"z", {}, 2, 0, 0, nullptr, nullptr, true);
    QIQI_TEST_CHECK(hint().text.empty());
    ui->SetCandidates(L"d", {L"在", L"左(~a)"}, 2, 0, 1);
    const auto wubi_hint = unwrapped(hint().text);
    QIQI_TEST_CHECK(wubi_hint.starts_with(L"五笔 86 拆字: 左") && wubi_hint.contains(L"全码 DAF"));

    SetMonitorMetricsOverrideForTest(MonitorMetrics{RECT{0, 0, 420, 230}, 96});
    std::vector<std::wstring> long_page(9, L"㐂");
    long_page.front() = L"器";
    ui->SetCandidates(L"zqi", long_page, long_page.size(), 0, 8, nullptr, &long_page, true);
    QIQI_TEST_CHECK(ui->ScrollOffset() > 0);
    ui->SetCandidates(L"zqi", long_page, long_page.size(), 0, 0, nullptr, &long_page, true);
    QIQI_TEST_CHECK(!hint().text.empty() && hint().rect.top >= 0 &&
                    ui->CandidateRect(0).bottom <= ui->CurrentHeight());
    ui->SetShowWubiDecomposition(false);
    QIQI_TEST_CHECK(hint().text.empty());
}

void TestWubiGlyphPreview() {
    using namespace wubi_annotation;
    const TsfTestCaseTrace trace(__func__);
    const auto previous_monitor = std::exchange(detail::MonitorMetricsOverrideStorage(),
        MonitorMetrics{RECT{0, 0, 1000, 800}, 96});
    const auto restore_monitor = gsl::finally([&]() noexcept {
        SetMonitorMetricsOverrideForTest(previous_monitor);
        SetHighContrastOverrideForTest(std::nullopt);
    });
    SetHighContrastOverrideForTest(false);

    WubiDecompositionIndex table;
    WubiDecomposition pair;
    WubiDecomposition five;
    QIQI_TEST_CHECK(table.OpenBundled() == S_OK && table.Lookup(L"双", pair) == S_OK &&
        table.Lookup(L"五", five) == S_OK);
    const std::array five_roots{GlyphRoot{L"五", L'G', true}};
    const auto formed = BuildGlyphKeys(five, five_roots, std::array<size_t, 1>{0}, 4);
    QIQI_TEST_CHECK(formed.size() == 4 && formed.front().target == KeyTarget::Root);
    QIQI_TEST_CHECK(gsl::at(formed, 1).target == KeyTarget::Stroke && gsl::at(formed, 1).index == 0 &&
        gsl::at(formed, 2).target == KeyTarget::Stroke && gsl::at(formed, 2).index == 1 &&
        formed.back().target == KeyTarget::Stroke && formed.back().index == 3);

    GlyphPreview glyph;
    glyph.scalar = L'双';
    glyph.roots = {{L"又", L'C', true}, {L"又", L'C', true}};
    glyph.owners = {0, 1};
    QIQI_TEST_CHECK(ParseStrokePath("M140 300 H440 V720 H140 Z", glyph.paths.emplace_back()) == S_OK);
    QIQI_TEST_CHECK(ParseStrokePath("M584 300 H884 V720 H584 Z", glyph.paths.emplace_back()) == S_OK);
    glyph.keys = BuildGlyphKeys(pair, glyph.roots, std::array<size_t, 2>{0, 1}, glyph.paths.size());
    QIQI_TEST_CHECK(glyph.keys.size() == 3 && glyph.keys.back().target == KeyTarget::Identifier);
    const auto path = std::filesystem::temp_directory_path() /
        std::format(L"qiqi-glyph-preview-{}-{}.dat", ::GetCurrentProcessId(), ::GetTickCount64());
    const auto remove = gsl::finally([&]() noexcept {
        std::error_code error;
        std::ignore = std::filesystem::remove(path, error);
        QIQI_TEST_CHECK_CLEANUP(!error);
    });
    const auto fingerprint = table.Fingerprint();
    const auto glyphs = std::span(&glyph, 1);
    QIQI_TEST_CHECK(WriteGlyphPack(path, fingerprint, glyphs) == S_OK);
    {
        GlyphPack legacy;
        QIQI_TEST_CHECK(legacy.Open(path, fingerprint) == S_OK);
    }
    QIQI_TEST_CHECK(WriteGlyphPack(path, fingerprint, glyphs, "Synthetic preview fixture\n") == S_OK);
    GlyphPack wrong_table;
    QIQI_TEST_CHECK(wrong_table.Open(path, fingerprint ^ 1u) == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH));

    const auto ui = MakeComObject<CandidateUI>(::GetModuleHandleW(nullptr));
    ui->SetUiLanguage(UiLanguage::EnUs);
    ui->SetWubiGlyphPackPathForTest(path);
    ui->SetShowWubiDecomposition(true, true);
    const auto check_keys = [&](std::wstring code, std::array<bool, 3> pressed, bool pinyin = false) {
        ui->SetCandidates(std::move(code), {L"双"}, 1, 0, 0, nullptr, nullptr, pinyin);
        const auto box = ui->WubiGlyphRectForTest();
        QIQI_TEST_CHECK(!::IsRectEmpty(&box) && box.top >= ui->CandidateRect(0).bottom);
        std::vector<std::pair<std::wstring, bool>> keys;
        for (const auto& item : ui->PaintItemsForTest()) {
            if (item.centered) keys.emplace_back(item.text, item.selected);
        }
        QIQI_TEST_CHECK((keys == std::vector<std::pair<std::wstring, bool>>{
            {L"C", pressed.front()}, {L"C", gsl::at(pressed, 1)}, {L"Y", pressed.back()}}));
    };
    check_keys(L"c", {true, false, false});
    check_keys(L"cc", {true, true, false});
    const auto check_identifier_label = [&](std::wstring_view expected) {
        QIQI_TEST_CHECK(std::ranges::any_of(ui->PaintItemsForTest(), [&](const CandidatePaintItem& item) {
            return !item.centered && item.text == expected;
        }));
    };
    check_identifier_label(L"Last-stroke identifier: Y");
    ui->SetUiLanguage(UiLanguage::ZhCn);
    check_identifier_label(L"末笔识别码：Y");
    ui->SetUiLanguage(UiLanguage::EnUs);
    check_keys(L"ccy", {true, true, true});
    check_keys(L"c", {true, false, false});
    check_keys(L"cz", {false, false, false});
    check_keys(L"c", {false, false, false}, true);
    check_keys(L"c", {true, false, false});
    ui->MoveWindowTo(RECT{20, 20, 40, 40});
    QIQI_TEST_CHECK(ui->Show(TRUE) == S_OK && ui->WindowHandle());

    const auto& skin = GetBuiltinImeSkins().front();
    ui->SetSkinSnapshot(ImeSkinSnapshot{skin.id, skin.palettes});
    for (const auto theme : {UiTheme::Light, UiTheme::Dark, UiTheme::HighContrast}) {
        SetHighContrastOverrideForTest(theme == UiTheme::HighContrast);
        ui->SetDisplayPreferences(theme, UiTextScale::Percent100, false);
        const auto items = ui->PaintItemsForTest();
        const auto first_root = std::ranges::find(items, L"1. 又", &CandidatePaintItem::text);
        QIQI_TEST_CHECK(first_root != items.end() && first_root->text_color_override);
        const auto box = ui->WubiGlyphRectForTest();
        const POINT inside{box.left + (box.right - box.left) / 4, (box.top + box.bottom) / 2};
        const POINT outside{box.left + 3, box.top + 3};
        const auto ink = PaintCandidatePixel(*ui.Get(), inside);
        const auto background = PaintCandidatePixel(*ui.Get(), outside);
        QIQI_TEST_CHECK(ink == *first_root->text_color_override && background != CLR_INVALID &&
            ColorContrastRatio(ink, background) >= 4.5);
        const POINT second{box.right - (box.right - box.left) / 4, inside.y};
        const auto unmatched = PaintCandidatePixel(*ui.Get(), second);
        QIQI_TEST_CHECK(unmatched != CLR_INVALID && ColorContrastRatio(unmatched, background) >= 3.0);
    }

    const auto check_text_fallback = [&] {
        const auto bounds = ui->WubiGlyphRectForTest();
        QIQI_TEST_CHECK(::IsRectEmpty(&bounds));
        const auto items = ui->PaintItemsForTest();
        QIQI_TEST_CHECK(std::ranges::any_of(items, [](const auto& item) { return item.text.starts_with(L"Wubi 86 split"); }));
    };
    SetHighContrastOverrideForTest(false);
    SetMonitorMetricsOverrideForTest(MonitorMetrics{RECT{0, 0, 270, 800}, 96});
    ui->SetDisplayPreferences(UiTheme::Light, UiTextScale::Percent100, true);
    ui->SetCandidates(L"cc", {L"双"}, 1, 0, 0);
    check_text_fallback();
    SetMonitorMetricsOverrideForTest(MonitorMetrics{RECT{0, 0, 1000, 800}, 96});
    ui->SetDisplayPreferences(UiTheme::Light, UiTextScale::Percent100, false);
    check_keys(L"cc", {true, true, false});

    ui->SetCandidates(L"k", {L"口"}, 1, 0, 0);
    check_text_fallback();
    ui->SetShowWubiDecomposition(true, false);
    ui->SetWubiGlyphPackPathForTest(path.wstring() + L".missing");
    ui->SetShowWubiDecomposition(true, true);
    ui->SetCandidates(L"c", {L"双"}, 1, 0, 0);
    check_text_fallback();
    QIQI_TEST_CHECK(ui->Show(FALSE) == S_OK);
}

void TestCandidateUI() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
    TestWubiDecompositionHintLayout();
    TestWubiGlyphPreview();
    auto ui = MakeComObject<CandidateUI>(::GetModuleHandleW(nullptr));

    // QueryInterface tests
    QIQI_TEST_CHECK(ui->QueryInterface(IID_IUnknown, nullptr) == E_INVALIDARG);
    void *dummy = nullptr;
    QIQI_TEST_CHECK(ui->QueryInterface(IID_IClassFactory, &dummy) == E_NOINTERFACE && dummy == nullptr);

    ComPtr<ITfUIElement> ui_elem;
    ComPtr<ITfCandidateListUIElement> cand_elem;
    QIQI_TEST_CHECK(SUCCEEDED(ui->QueryInterface(IID_ITfUIElement, &ui_elem)) && ui_elem);
    QIQI_TEST_CHECK(SUCCEEDED(ui->QueryInterface(IID_ITfCandidateListUIElement, &cand_elem)) && cand_elem);
    ui_elem.Reset();

    // Metadata & invalid arg checks
    QIQI_TEST_CHECK(ui->GetDescription(nullptr) == E_INVALIDARG);
    ScopedBstr desc;
    QIQI_TEST_CHECK(SUCCEEDED(ui->GetDescription(desc.Put())) && desc.IsValid());

    QIQI_TEST_CHECK(ui->GetGUID(nullptr) == E_INVALIDARG);
    GUID guid{};
    QIQI_TEST_CHECK(SUCCEEDED(ui->GetGUID(&guid)) && IsEqualGUID(guid, kGuidCandidateUIElement));

    QIQI_TEST_CHECK(ui->GetUpdatedFlags(nullptr) == E_INVALIDARG);
    DWORD flags = 0;
    QIQI_TEST_CHECK(SUCCEEDED(ui->GetUpdatedFlags(&flags)) && flags != 0);

    QIQI_TEST_CHECK(ui->GetDocumentMgr(nullptr) == E_INVALIDARG);
    ITfDocumentMgr* doc_mgr = nullptr;
    QIQI_TEST_CHECK(ui->GetDocumentMgr(&doc_mgr) == E_FAIL && doc_mgr == nullptr);

    QIQI_TEST_CHECK(ui->IsShown(nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(ui->GetCount(nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(
        ui->GetSelection(static_cast<UINT*>(nullptr)) == E_INVALIDARG);
    QIQI_TEST_CHECK(ui->GetString(0, nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(ui->GetPageIndex(nullptr, 0, nullptr) == E_INVALIDARG);
    QIQI_TEST_CHECK(ui->GetCurrentPage(nullptr) == E_INVALIDARG);

    // Empty candidate state
    UINT count = 99;
    QIQI_TEST_CHECK(SUCCEEDED(ui->GetCount(&count)) && count == 0);
    UINT sel = 99;
    QIQI_TEST_CHECK(ui->GetSelection(&sel) == S_FALSE && sel == 99);
    UINT page_cnt = 99;
    QIQI_TEST_CHECK(SUCCEEDED(ui->GetPageIndex(nullptr, 0, &page_cnt)) && page_cnt == 0);
    ScopedBstr str;
    QIQI_TEST_CHECK(ui->GetString(0, str.Put()) == E_INVALIDARG);

    // Show empty window in Chinese and English UI modes and trigger WM_PAINT
    ui->SetUiLanguage(UiLanguage::ZhCn);
    QIQI_TEST_CHECK(SUCCEEDED(ui->Show(TRUE)));
    BOOL shown = FALSE;
    QIQI_TEST_CHECK(SUCCEEDED(ui->IsShown(&shown)) && shown == TRUE);
    const RECT normal_rc{100, 100, 150, 125};
    ui->MoveWindowTo(normal_rc);
    MSG msg{};
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    ui->SetUiLanguage(UiLanguage::EnUs);
    if (ui->WindowHandle()) {
        ::InvalidateRect(ui->WindowHandle(), nullptr, TRUE);
    }
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    // Multi-page candidate state (7 candidates, page_size 5, page 1, selected 1 -> index 6)
    std::vector<std::wstring> cands = {L"一", L"二", L"三", L"四", L"五", L"六", L"七"};
    ui->SetCandidates(L"abcd", cands, 5, 1, 1);

    // Also test page_size=0 fallback while hidden
    QIQI_TEST_CHECK(SUCCEEDED(ui->Show(FALSE)));
    ui->MoveWindowTo(normal_rc);
    ui->SetCandidates(L"abcd", cands, 0, 1, 1);
    QIQI_TEST_CHECK(SUCCEEDED(ui->Show(TRUE)));

    QIQI_TEST_CHECK(SUCCEEDED(ui->GetCount(&count)) && count == 7);
    QIQI_TEST_CHECK(SUCCEEDED(ui->GetSelection(&sel)) && sel == 6);
    UINT cur_page = 0;
    QIQI_TEST_CHECK(SUCCEEDED(ui->GetCurrentPage(&cur_page)) && cur_page == 1);
    QIQI_TEST_CHECK(SUCCEEDED(ui->SetPageIndex(nullptr, 0)));

    std::array<UINT, 4> page_indices{};
    QIQI_TEST_CHECK(SUCCEEDED(ui->GetPageIndex(page_indices.data(), 4, &page_cnt)) && page_cnt == 2);
    QIQI_TEST_CHECK(gsl::at(page_indices, 0) == 0 && gsl::at(page_indices, 1) == 5);

    QIQI_TEST_CHECK(SUCCEEDED(ui->GetString(6, str.Put())) && str.IsValid());
    QIQI_TEST_CHECK(std::wstring(str.Get()) == L"七");
    QIQI_TEST_CHECK(ui->GetString(7, str.Put()) == E_INVALIDARG);

    // Test off-screen work area clamping, long candidate auto-sizing, Direct2D/DirectWrite CJK Ext-B & Emoji rendering, DPI change, & mouse click selection
    QIQI_TEST_CHECK(ui->IsDirectWriteActive());
    ui->SetUiLanguage(UiLanguage::EnUs);
    std::vector<std::wstring> long_cands = {
        L"恭恭敬敬一二三四", L"𠀀𠀁生僻字🚀", L"花花世界五六七八", L"劳苦功高九十", L"芙蓉出水"};
    ui->SetCandidates(L"aaaa", long_cands, 5, 0, 0);
    QIQI_TEST_CHECK(ui->CurrentWidth() > CandidateUI::kPopupWidth);

    if (ui->WindowHandle()) {
        // Click before callback is set (exercises early return when !select_callback_)
        ::SendMessageW(ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 42));
    }

    size_t clicked_idx = 99;
    ui->SetSelectCallback([&clicked_idx](size_t idx) { clicked_idx = idx; });
    if (ui->WindowHandle()) {
        ::SendMessageW(ui->WindowHandle(), WM_MOUSEACTIVATE, 0, 0);
        ::SendMessageW(ui->WindowHandle(), WM_DPICHANGED, MAKEWPARAM(144, 144), 0);
        // MoveWindowTo while dpi_ is 144 and window DPI is 96 (exercises wnd_dpi != dpi_ rescaling)
        ui->MoveWindowTo(normal_rc);
        ::SendMessageW(ui->WindowHandle(), WM_DPICHANGED, MAKEWPARAM(96, 96), 0);
        // Click outside candidate rects (miss) then inside candidate 0 (hit)
        ::SendMessageW(ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        QIQI_TEST_CHECK(clicked_idx == 99);
        ::SendMessageW(ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 42));
        QIQI_TEST_CHECK(clicked_idx == 0);

        // Single-page candidate list (5 items, page_size 5) does not reserve page-turn chevron buttons
        QIQI_TEST_CHECK(ui->PrevPageButtonRect().right == 0 && ui->NextPageButtonRect().right == 0);

        // Multi-page D2D chevron indicators & mouse page-turn click testing
        ui->SetCandidates(L"abcd", cands, 5, 0, 0);
        const RECT prev_rc = ui->PrevPageButtonRect();
        const RECT next_rc = ui->NextPageButtonRect();
        QIQI_TEST_CHECK(prev_rc.right > prev_rc.left && next_rc.right > next_rc.left);
        const LPARAM prev_pt = MAKELPARAM((prev_rc.left + prev_rc.right) / 2, (prev_rc.top + prev_rc.bottom) / 2);
        const LPARAM next_pt = MAKELPARAM((next_rc.left + next_rc.right) / 2, (next_rc.top + next_rc.bottom) / 2);
        // Click before page_turn_callback_ is set (exercises !page_turn_callback_ guard)
        ::SendMessageW(ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, next_pt);
        int page_turn_dir = 0; // -1 = prev, +1 = next
        ui->SetPageTurnCallback([&page_turn_dir](bool next) { page_turn_dir = next ? 1 : -1; });
        // On page 0, clicking prev chevron is disabled (no-op), clicking next chevron turns to next page (+1)
        ::SendMessageW(ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, prev_pt);
        QIQI_TEST_CHECK(page_turn_dir == 0);
        ::SendMessageW(ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, next_pt);
        QIQI_TEST_CHECK(page_turn_dir == 1);

        // On last page (page 1 of 2), clicking next chevron is disabled, clicking prev chevron turns to prev page (-1)
        page_turn_dir = 0;
        ui->SetCandidates(L"abcd", cands, 5, 1, 0);
        const RECT p1_prev_rc = ui->PrevPageButtonRect();
        const RECT p1_next_rc = ui->NextPageButtonRect();
        const LPARAM p1_prev_pt = MAKELPARAM((p1_prev_rc.left + p1_prev_rc.right) / 2, (p1_prev_rc.top + p1_prev_rc.bottom) / 2);
        const LPARAM p1_next_pt = MAKELPARAM((p1_next_rc.left + p1_next_rc.right) / 2, (p1_next_rc.top + p1_next_rc.bottom) / 2);
        ::SendMessageW(ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, p1_next_pt);
        QIQI_TEST_CHECK(page_turn_dir == 0);
        ::SendMessageW(ui->WindowHandle(), WM_LBUTTONDOWN, MK_LBUTTON, p1_prev_pt);
        QIQI_TEST_CHECK(page_turn_dir == -1);
    }

    const RECT far_rc{99999, 99999, 100050, 100025};
    ui->MoveWindowTo(far_rc);
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    ui->SetUiElementId(42);
    QIQI_TEST_CHECK(ui->UiElementId() == 42);

    // Verify GDI fallback PaintPopup path when Direct2D target is unavailable (multi-page, single-page, and empty)
    ui->DisableDirect2DForTest();
    QIQI_TEST_CHECK(!ui->IsDirectWriteActive());
    ui->SetCandidates(L"abcd", cands, 5, 0, 0);
    if (ui->WindowHandle()) {
        ::InvalidateRect(ui->WindowHandle(), nullptr, TRUE);
        ::UpdateWindow(ui->WindowHandle());
    }
    ui->SetCandidates(L"xy", {}, 5, 0, 0);
    if (ui->WindowHandle()) {
        ::InvalidateRect(ui->WindowHandle(), nullptr, TRUE);
        ::UpdateWindow(ui->WindowHandle());
    }

    QIQI_TEST_CHECK(SUCCEEDED(ui->Show(FALSE)));
    QIQI_TEST_CHECK(SUCCEEDED(ui->IsShown(&shown)) && shown == FALSE);
    const HWND old_window = ui->WindowHandle();
    QIQI_TEST_CHECK(old_window && ui->DestroyPopupWindow());
    QIQI_TEST_CHECK(!::IsWindow(old_window) && !ui->WindowHandle() && ui->DestroyPopupWindow());
    QIQI_TEST_CHECK(ui->Show(TRUE) == S_OK && ui->WindowHandle());
    const HWND recreated = ui->WindowHandle();
    bool wrong_thread_destroyed = true;
    {
        const std::jthread worker([&]() { wrong_thread_destroyed = ui->DestroyPopupWindow(); });
    }
    QIQI_TEST_CHECK(!wrong_thread_destroyed && ui->WindowHandle() == recreated && ::IsWindow(recreated));
    QIQI_TEST_CHECK(::DestroyWindow(recreated) && !ui->WindowHandle());
    QIQI_TEST_CHECK(ui->Show(TRUE) == S_OK && ui->WindowHandle());
    QIQI_TEST_CHECK(ui->DestroyPopupWindow());

    cand_elem.Reset();
    QIQI_TEST_CHECK(ui.Detach()->Release() == 0);
}

} // namespace qiqi::test::candidate_cases
