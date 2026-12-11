// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.foundation.h>

namespace qiqi {

using SettingsProtocolLauncherForTest = HRESULT (*)(
    ABI::Windows::Foundation::IAsyncOperation<bool>** operation) noexcept;
SettingsProtocolLauncherForTest SetSettingsProtocolLauncherForTest(
    SettingsProtocolLauncherForTest launcher) noexcept;

} // namespace qiqi
