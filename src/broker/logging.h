// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include "common/platform/brokerctrl.h"
#include "common/support/guids.h"

namespace qiqi::broker::diag {

inline constexpr GUID kProviderId =
    kGuidConfigBrokerEtwProvider;

HRESULT Initialize(config::BrokerEndpoint endpoint) noexcept;
void Shutdown() noexcept;

} // namespace qiqi::broker::diag
