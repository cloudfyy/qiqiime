// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include "common/version.h"

#include <winver.h>
#include <array>
#include <format>
#include <string>
#include <string_view>

namespace qiqi::test {

inline void CheckLocalizedVersionStrings(HMODULE module, std::wstring_view filename,
    std::wstring_view zh_name, std::wstring_view en_name) {
    struct LocalizedVersion {
        LANGID language;
        std::wstring_view prefix;
        std::wstring_view name;
    };
    const std::array locales{
        LocalizedVersion{MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED), L"\\StringFileInfo\\080404b0\\", zh_name},
        LocalizedVersion{MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), L"\\StringFileInfo\\040904b0\\", en_name},
    };
    for (const auto& locale : locales) {
        const HRSRC entry = ::FindResourceExW(module, RT_VERSION, MAKEINTRESOURCEW(VS_VERSION_INFO), locale.language);
        QIQI_TEST_CHECK(entry != nullptr);
        const HGLOBAL loaded = ::LoadResource(module, entry);
        QIQI_TEST_CHECK(loaded != nullptr);
        const void* data = ::LockResource(loaded);
        QIQI_TEST_CHECK(data != nullptr);
        void* value = nullptr;
        UINT length = 0;
        QIQI_TEST_CHECK(::VerQueryValueW(data, L"\\VarFileInfo\\Translation", &value, &length) &&
                        value && length == sizeof(DWORD));
        const DWORD translation = *static_cast<const DWORD*>(value);
        QIQI_TEST_CHECK(LOWORD(translation) == locale.language && HIWORD(translation) == 1200);

        const auto query_string = [&](std::wstring_view field) {
            const auto key = std::wstring(locale.prefix).append(field);
            void* text = nullptr;
            UINT count = 0;
            QIQI_TEST_CHECK(::VerQueryValueW(data, key.c_str(), &text, &count) && text && count > 0);
            const std::wstring_view result(static_cast<const wchar_t*>(text), count);
            QIQI_TEST_CHECK(result.back() == L'\0');
            return result.substr(0, count - 1);
        };
        QIQI_TEST_CHECK(query_string(L"FileDescription") == std::format(L"{} - {}", locale.name, version::kArchW));
        QIQI_TEST_CHECK(query_string(L"InternalName") == filename);
        QIQI_TEST_CHECK(query_string(L"OriginalFilename") == filename);
        QIQI_TEST_CHECK(query_string(L"FileVersion") == version::kFullVersionW);
        QIQI_TEST_CHECK(query_string(L"ProductVersion") == version::kFullVersionW);
        QIQI_TEST_CHECK(query_string(L"CompanyName") == L"cloudfyy (https://github.com/cloudfyy/qiqiime)");
        QIQI_TEST_CHECK(query_string(L"ProductName") == L"QiQi");
    }
}

} // namespace qiqi::test
