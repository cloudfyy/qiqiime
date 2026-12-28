// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/support.h"
#include "common/platform/fileutil.h"
#include "common/support/RAII.h"
#include "common/version.h"
#include "common/version_resource.h"

#include <winver.h>
#include <cstddef>
#include <vector>

namespace qiqi::test {

void RunSettingsVersionTests() {
    auto path = GetModuleFilePath(nullptr);
    QIQI_TEST_CHECK(!path.empty());
    path.replace_filename(L"QiQiIMESettings.exe");

    const DWORD size = ::GetFileVersionInfoSizeW(path.c_str(), nullptr);
    QIQI_TEST_CHECK(size > 0);
    std::vector<std::byte> data(size);
    QIQI_TEST_CHECK(::GetFileVersionInfoW(path.c_str(), 0, size, data.data()));

    void* value = nullptr;
    UINT length = 0;
    QIQI_TEST_CHECK(::VerQueryValueW(data.data(), L"\\", &value, &length));
    QIQI_TEST_CHECK(value != nullptr && length >= sizeof(VS_FIXEDFILEINFO));
    const auto* info = static_cast<const VS_FIXEDFILEINFO*>(value);
    QIQI_TEST_CHECK(info->dwSignature == VS_FFI_SIGNATURE);
    QIQI_TEST_CHECK(info->dwFileType == VFT_APP);
    QIQI_TEST_CHECK(info->dwFileSubtype == 0);
    QIQI_TEST_CHECK(HIWORD(info->dwFileVersionMS) == version::kMajor);
    QIQI_TEST_CHECK(LOWORD(info->dwFileVersionMS) == version::kMinor);
    QIQI_TEST_CHECK(HIWORD(info->dwFileVersionLS) == version::kPatch);
    QIQI_TEST_CHECK(LOWORD(info->dwFileVersionLS) == version::kTweak);
    QIQI_TEST_CHECK(info->dwProductVersionMS == info->dwFileVersionMS);
    QIQI_TEST_CHECK(info->dwProductVersionLS == info->dwFileVersionLS);

    const ScopedModule resource(::LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE));
    QIQI_TEST_CHECK(resource.IsValid());
    CheckLocalizedVersionStrings(resource.Get(), L"QiQiIMESettings.exe", L"奇奇五笔设置", L"QiQi Settings");
    const auto icons =
        InspectIconGroupResource(
            resource.Get());
    QIQI_TEST_CHECK(
        icons.count >= 6 &&
        icons.HasHighResolutionFrame());
}

} // namespace qiqi::test
