// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <winrt/Windows.Foundation.h>

namespace qiqi::host::activation {

winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> ProbeWriteRelayAsync();

} // namespace qiqi::host::activation
