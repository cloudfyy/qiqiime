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
#include "ime/ui/candlayout.h"
#include "ime/ui/candobj.h"

#include <windows.h>
#include <commctrl.h>
#include <oleauto.h>
#include <wrl/client.h>
#include <gsl/gsl>
#include <algorithm>
#include <array>
#include <initializer_list>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ime/ui/candidate.h"

namespace qiqi::test::candidate_cases {

using Microsoft::WRL::ComPtr;

namespace {

class MockFrameworkInputPane final
    : public ComObjectBase<MockFrameworkInputPane, IFrameworkInputPane> {
public:
    MockFrameworkInputPane() = default;

    STDMETHODIMP Advise(IUnknown*, IFrameworkInputPaneHandler*, DWORD*) noexcept override {
        return E_NOTIMPL;
    }

    STDMETHODIMP AdviseWithHWND(
        HWND host, IFrameworkInputPaneHandler* handler, DWORD* cookie) noexcept override {
        ++advise_calls;
        advised_host = host;
        if (!handler || !cookie) return E_POINTER;
        if (FAILED(advise_result)) return advise_result;
        registered_handler_ = handler;
        ++next_cookie;
        *cookie = next_cookie;
        advised_cookie = next_cookie;
        return S_OK;
    }

    STDMETHODIMP Unadvise(DWORD cookie) noexcept override {
        ++unadvise_calls;
        if (FAILED(unadvise_result)) return unadvise_result;
        if (cookie != advised_cookie) return E_INVALIDARG;
        ResetComPtrNoThrow(registered_handler_);
        return S_OK;
    }

    STDMETHODIMP Location(RECT* location) noexcept override {
        if (!location) return E_POINTER;
        ++location_calls;
        if (FAILED(location_result)) return location_result;
        *location = current_location;
        return S_OK;
    }

    HRESULT Show(const RECT& location) noexcept {
        current_location = location;
        [[gsl::suppress("f.6")]]
        return registered_handler_ ? registered_handler_->Showing(&current_location, TRUE) : S_OK;
    }

    HRESULT Hide() noexcept {
        current_location = {};
        [[gsl::suppress("f.6")]]
        return registered_handler_ ? registered_handler_->Hiding(TRUE) : S_OK;
    }

    HRESULT advise_result = S_OK;
    HRESULT unadvise_result = S_OK;
    HRESULT location_result = S_OK;
    RECT current_location{};
    HWND advised_host = nullptr;
    DWORD advised_cookie = 0;
    DWORD next_cookie = 40;
    size_t advise_calls = 0;
    size_t unadvise_calls = 0;
    size_t location_calls = 0;

private:
    friend ComObjectBase;
    ~MockFrameworkInputPane() noexcept = default;
    ComPtr<IFrameworkInputPaneHandler> registered_handler_;
};

void PumpCandidateInputPaneMessages() {
    MSG message{};
    while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        QIQI_TEST_CHECK(message.message != WM_QUIT);
        ::TranslateMessage(&message);
        ::DispatchMessageW(&message);
    }
}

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
    const auto ui = MakeComObject<CandidateUI>(::GetModuleHandleW(nullptr));
    ui->SetCandidates(L"ab", {L"one", L"two"}, 5, 0, 1);
    ui->SetUiElementId(77);
    const RECT caret{100, 100, 102, 124};
    ui->MoveWindowTo(caret, edit.Get());
    QIQI_TEST_CHECK(ui->Show(TRUE) == S_OK);
    QIQI_TEST_CHECK(::GetWindow(ui->WindowHandle(), GW_OWNER) == first.Get());
    ui->MoveWindowTo(caret, second.Get());
    QIQI_TEST_CHECK(ui->WindowHandle() && ::GetWindow(ui->WindowHandle(), GW_OWNER) == second.Get());
    QIQI_TEST_CHECK(::IsWindowVisible(ui->WindowHandle()) && ::GetFocus() == focus);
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
    QIQI_TEST_CHECK(ui->Show(TRUE) == S_OK);
    QIQI_TEST_CHECK(::GetWindow(ui->WindowHandle(), GW_OWNER) == first.Get());
    first.Reset();
    QIQI_TEST_CHECK(!ui->WindowHandle() && ui->IsShown(&shown) == S_OK && !shown);
    ui->MoveWindowTo(caret, second.Get());
    QIQI_TEST_CHECK(ui->Show(TRUE) == S_OK);
    QIQI_TEST_CHECK(::GetWindow(ui->WindowHandle(), GW_OWNER) == second.Get());
    QIQI_TEST_CHECK(ui->DestroyPopupWindow() && ::IsWindow(second.Get()) && ::GetFocus() == focus);

    const auto owned = MakeComObject<CandidateUI>(::GetModuleHandleW(nullptr));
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
    QIQI_TEST_CHECK(owned->WindowHandle() &&
                    ::GetWindow(owned->WindowHandle(), GW_OWNER) == retry_owner.Get() &&
                    ::IsWindowVisible(owned->WindowHandle()));

    const HWND stale_owner = retry_owner.Get();
    ::DestroyWindow(stale_owner);
    QIQI_TEST_CHECK(!::IsWindow(stale_owner) && !owned->WindowHandle());
    owned->MoveWindowTo(caret, stale_owner, true);
    QIQI_TEST_CHECK(!owned->WindowHandle() && owned->IsShown(&owned_shown) == S_OK && !owned_shown);
    owned->MoveWindowTo(caret, second.Get(), true);
    QIQI_TEST_CHECK(owned->WindowHandle() &&
                    ::GetWindow(owned->WindowHandle(), GW_OWNER) == second.Get() &&
                    ::IsWindowVisible(owned->WindowHandle()));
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
    ui->MoveWindowTo(caret, host.Get(), true);
    QIQI_TEST_CHECK(
        pane->advise_calls == 1 &&
        pane->advised_host == host.Get());
    QIQI_TEST_CHECK(
        ui->Show(TRUE) == S_OK &&
        ui->WindowHandle());
    PumpCandidateInputPaneMessages();
    RECT candidate{};
    QIQI_TEST_CHECK(
        ::GetWindowRect(
            ui->WindowHandle(), &candidate));
    CheckRectOutsideCandidateOcclusion(
        candidate, docked);
    QIQI_TEST_CHECK(candidate.top == 292);
    CandidateInputPaneSnapshot status =
        ui->InputPaneStatusForTest();
    QIQI_TEST_CHECK(
        status.bound &&
        status.advise_result == S_OK &&
        status.location_result == S_OK &&
        status.notification_result == S_OK &&
        status.occlusion &&
        ::EqualRect(
            &*status.occlusion, &docked));
    constexpr RECT invalid_pane{
        600, 500, 500, 400};
    QIQI_TEST_CHECK(
        pane->Show(invalid_pane) ==
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    QIQI_TEST_CHECK(
        ui->InputPaneStatusForTest()
            .notification_result ==
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA));

    QIQI_TEST_CHECK(pane->Hide() == S_OK);
    PumpCandidateInputPaneMessages();
    QIQI_TEST_CHECK(
        ::GetWindowRect(
            ui->WindowHandle(), &candidate));
    QIQI_TEST_CHECK(
        candidate.top == 384 &&
        candidate.bottom <= work.bottom);

    QIQI_TEST_CHECK(pane->Show(floating) == S_OK);
    PumpCandidateInputPaneMessages();
    QIQI_TEST_CHECK(
        ::GetWindowRect(
            ui->WindowHandle(), &candidate));
    CheckRectOutsideCandidateOcclusion(
        candidate, floating);

    SetMonitorMetricsOverrideForTest(
        MonitorMetrics{work, 144});
    ui->MoveWindowTo(caret, host.Get(), true);
    QIQI_TEST_CHECK(
        ::GetWindowRect(
            ui->WindowHandle(), &candidate));
    CheckRectOutsideCandidateOcclusion(
        candidate, floating);
    QIQI_TEST_CHECK(
        candidate.left >= work.left &&
        candidate.top >= work.top &&
        candidate.right <= work.right &&
        candidate.bottom <= work.bottom);
    SetMonitorMetricsOverrideForTest(
        MonitorMetrics{work, 96});

    QIQI_TEST_CHECK(pane->Show(work) == S_OK);
    PumpCandidateInputPaneMessages();
    BOOL shown = TRUE;
    QIQI_TEST_CHECK(
        ui->IsShown(&shown) == S_OK &&
        !shown && ui->WindowHandle() &&
        !::IsWindowVisible(ui->WindowHandle()));
    QIQI_TEST_CHECK(
        ui->Show(TRUE) == S_FALSE &&
        !::IsWindowVisible(ui->WindowHandle()));
    QIQI_TEST_CHECK(pane->Hide() == S_OK);
    PumpCandidateInputPaneMessages();
    QIQI_TEST_CHECK(
        ::IsWindowVisible(ui->WindowHandle()));

    ui->MoveWindowTo(
        caret, replacement.Get(), true);
    QIQI_TEST_CHECK(
        pane->advise_calls == 2 &&
        pane->unadvise_calls == 1 &&
        pane->advised_host == replacement.Get());
    status = ui->InputPaneStatusForTest();
    QIQI_TEST_CHECK(
        status.bound &&
        !status.occlusion);
    QIQI_TEST_CHECK(ui->DestroyPopupWindow());
    status = ui->InputPaneStatusForTest();
    QIQI_TEST_CHECK(
        !status.bound &&
        pane->unadvise_calls == 2);

    const auto failed_pane =
        MakeComObject<MockFrameworkInputPane>();
    failed_pane->advise_result =
        HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
    const auto failed_ui =
        MakeComObject<CandidateUI>(
            ::GetModuleHandleW(nullptr));
    failed_ui->SetInputPaneProviderForTest(
        failed_pane);
    failed_ui->SetCandidates(
        L"abcd", {L"one"}, 5, 0, 0);
    failed_ui->MoveWindowTo(
        caret, host.Get());
    QIQI_TEST_CHECK(
        failed_ui->Show(TRUE) == S_OK &&
        failed_ui->WindowHandle());
    const auto failed_status =
        failed_ui->InputPaneStatusForTest();
    QIQI_TEST_CHECK(
        !failed_status.bound &&
        failed_status.advise_result ==
            HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));

    const auto failed_location =
        MakeComObject<MockFrameworkInputPane>();
    failed_location->location_result =
        HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    const auto location_ui =
        MakeComObject<CandidateUI>(
            ::GetModuleHandleW(nullptr));
    location_ui->SetInputPaneProviderForTest(
        failed_location);
    location_ui->SetCandidates(
        L"abcd", {L"one"}, 5, 0, 0);
    location_ui->MoveWindowTo(
        caret, host.Get());
    QIQI_TEST_CHECK(
        location_ui->Show(TRUE) == S_OK &&
        location_ui->WindowHandle());
    const auto location_status =
        location_ui->InputPaneStatusForTest();
    QIQI_TEST_CHECK(
        location_status.bound &&
        location_status.location_result ==
            HRESULT_FROM_WIN32(ERROR_INVALID_DATA));

    const auto failed_unadvise =
        MakeComObject<MockFrameworkInputPane>();
    failed_unadvise->unadvise_result =
        HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
    const auto unadvise_ui =
        MakeComObject<CandidateUI>(
            ::GetModuleHandleW(nullptr));
    unadvise_ui->SetInputPaneProviderForTest(
        failed_unadvise);
    unadvise_ui->SetCandidates(
        L"abcd", {L"one"}, 5, 0, 0);
    unadvise_ui->MoveWindowTo(
        caret, host.Get());
    QIQI_TEST_CHECK(
        unadvise_ui->Show(TRUE) == S_OK &&
        unadvise_ui->WindowHandle());
    QIQI_TEST_CHECK(
        unadvise_ui->DestroyPopupWindow());
    const auto unadvise_status =
        unadvise_ui->InputPaneStatusForTest();
    QIQI_TEST_CHECK(
        !unadvise_status.bound &&
        unadvise_status.unadvise_result ==
            HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));

    const auto zero_cookie_pane =
        MakeComObject<MockFrameworkInputPane>();
    zero_cookie_pane->next_cookie =
        (std::numeric_limits<DWORD>::max)();
    const auto zero_cookie_ui =
        MakeComObject<CandidateUI>(
            ::GetModuleHandleW(nullptr));
    zero_cookie_ui->SetInputPaneProviderForTest(
        zero_cookie_pane);
    zero_cookie_ui->SetCandidates(
        L"abcd", {L"one"}, 5, 0, 0);
    zero_cookie_ui->MoveWindowTo(
        caret, host.Get());
    QIQI_TEST_CHECK(
        zero_cookie_pane->advised_cookie == 0 &&
        zero_cookie_ui->InputPaneStatusForTest().bound);
    QIQI_TEST_CHECK(
        zero_cookie_ui->DestroyPopupWindow() &&
        zero_cookie_pane->unadvise_calls == 1 &&
        !zero_cookie_ui->InputPaneStatusForTest().bound);
}

void TestCandidateUI() {
    const qiqi::test::TsfTestCaseTrace test_case_trace(__func__);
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
