// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ime/ui/candinputpane.h"
#include "common/log/logger.h"
#include <gsl/gsl>
#include <utility>

namespace qiqi {

HRESULT CandidateInputPane::ReadOcclusion(std::optional<RECT>& occlusion) noexcept {
    if (FAILED(create_result_)) return create_result_;
    if (!provider_) {
        [[gsl::suppress("f.6")]]
        create_result_ = ::CoCreateInstance(
            CLSID_FrameworkInputPane, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(provider_.ReleaseAndGetAddressOf()));
        if (SUCCEEDED(create_result_) && !provider_) create_result_ = E_UNEXPECTED;
        if (!log::CheckHResult(create_result_, "CandidateInputPane::CoCreateInstance", log::Level::debug)) {
            return create_result_;
        }
    }

    const auto provider = provider_;
    RECT rect{};
    [[gsl::suppress("f.6")]]
    const HRESULT hr = provider->Location(&rect);
    const bool invalid = hr == S_OK && (rect.right < rect.left || rect.bottom < rect.top);
    const HRESULT result = invalid ? HRESULT_FROM_WIN32(ERROR_INVALID_DATA) : hr;
    if (std::exchange(location_result_, result) != result && result != S_OK) {
        QIQI_LOG_CAT_DEBUG(log::Keyword::UI, "CandidateInputPane(stage={}, hr=0x{:08x})",
            invalid ? "invalid-location" : "location", gsl::narrow_cast<unsigned int>(result));
    }
    if (result == S_OK) {
        occlusion = ::IsRectEmpty(&rect) ? std::nullopt : std::optional{rect};
    }
    return result;
}

void CandidateInputPane::SetProviderForTest(
    Microsoft::WRL::ComPtr<IFrameworkInputPane> provider) noexcept {
    provider_ = std::move(provider);
    create_result_ = S_OK;
    location_result_ = S_OK;
}

} // namespace qiqi
