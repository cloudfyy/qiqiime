// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <shobjidl.h>
#include <wrl/client.h>
#include <optional>

namespace qiqi {

class CandidateInputPane final {
public:
    HRESULT ReadOcclusion(std::optional<RECT>& occlusion) noexcept;
    void AllowProviderCreationRetry() noexcept { create_result_ = S_OK; }
    void SetProviderForTest(
        Microsoft::WRL::ComPtr<IFrameworkInputPane> provider) noexcept;

private:
    Microsoft::WRL::ComPtr<IFrameworkInputPane> provider_;
    HRESULT create_result_ = S_OK;
    HRESULT location_result_ = S_OK;
};

} // namespace qiqi
