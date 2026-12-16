// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/support.h"
#include "common/config/cfgreg.h"
#include "common/support/RAII.h"

#include <objbase.h>
#include <sddl.h>
#include <filesystem>
#include <memory>
#include <optional>

namespace qiqi::test {

class ConfigRegistryFixture final {
public:
#pragma warning(suppress : 26455) // Fixture setup intentionally reports construction failures.
    ConfigRegistryFixture()
        : previous_(HasConfigRegistrySubKeyOverride() ? GetActiveConfigRegistrySubKey() : nullptr) {
        GUID id{};
        QIQI_TEST_CHECK(SUCCEEDED(::CoCreateGuid(&id)));
        std::array<wchar_t, 39> text{};
        QIQI_TEST_CHECK(::StringFromGUID2(id, text.data(), gsl::narrow_cast<int>(text.size())) != 0);
        subkey_ = L"Software\\QiQiIME_ConfigTest_" + std::wstring(text.data());
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        QIQI_TEST_CHECK(::ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;OICI;KA;;;OW)(A;OICI;KA;;;SY)(A;OICI;KA;;;BA)",
            SDDL_REVISION_1, &descriptor, nullptr));
        const ScopedLocalAlloc release(descriptor);
        SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
        DWORD disposition = 0;
        const LSTATUS created = ::RegCreateKeyExW(HKEY_CURRENT_USER, subkey_.c_str(), 0, nullptr,
            REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, &security, key_.Put(), &disposition);
        if (created != ERROR_SUCCESS) {
            std::fprintf(stderr, "[FAIL] Creating isolated config registry failed (error=%ld).\n", created);
        }
        QIQI_TEST_CHECK(created == ERROR_SUCCESS && disposition == REG_CREATED_NEW_KEY);
        SetConfigRegistrySubKeyOverrideForTest(subkey_.c_str());
    }

    ~ConfigRegistryFixture() noexcept {
        SetConfigRegistrySubKeyOverrideForTest(previous_);
        key_.Reset();
        const LSTATUS removed = ::RegDeleteTreeW(HKEY_CURRENT_USER, subkey_.c_str());
        if (removed != ERROR_SUCCESS) {
            std::fprintf(stderr, "[FAIL] Removing isolated config registry failed (error=%ld).\n", removed);
        }
        QIQI_TEST_CHECK_CLEANUP(removed == ERROR_SUCCESS);
    }

    ConfigRegistryFixture(const ConfigRegistryFixture&) = delete;
    ConfigRegistryFixture& operator=(const ConfigRegistryFixture&) = delete;
    ConfigRegistryFixture(ConfigRegistryFixture&&) = delete;
    ConfigRegistryFixture& operator=(ConfigRegistryFixture&&) = delete;

    const std::wstring& Subkey() const noexcept { return subkey_; }
    HKEY Get() const noexcept { return key_.Get(); }

private:
    std::wstring subkey_;
    const wchar_t* previous_;
    ScopedRegKey key_;
};

class ConfigTestEnvironment final {
public:
#pragma warning(suppress : 26455) // Fixture setup intentionally reports construction failures.
    ConfigTestEnvironment()
        : appdata_directory_(std::filesystem::temp_directory_path() /
              std::filesystem::path(registry_.Subkey()).filename()) {
        wchar_t* previous = nullptr;
        size_t length = 0;
        QIQI_TEST_CHECK(_wdupenv_s(&previous, &length, L"LOCALAPPDATA") == 0);
        previous_appdata_.reset(previous);
        QIQI_TEST_CHECK(std::filesystem::create_directory(appdata_directory_));
        QIQI_TEST_CHECK(_wputenv_s(L"LOCALAPPDATA", appdata_directory_.c_str()) == 0);
        test_local_.emplace(appdata_directory_.c_str());
    }

    ~ConfigTestEnvironment() noexcept {
        QIQI_TEST_CHECK_CLEANUP(_wputenv_s(
            L"LOCALAPPDATA", previous_appdata_ ? previous_appdata_.get() : L"") == 0);
        try {
            std::error_code error;
            std::filesystem::remove_all(appdata_directory_, error);
            if (error) {
                std::fprintf(stderr, "[FAIL] Removing isolated app data failed (error=%d).\n", error.value());
            }
            QIQI_TEST_CHECK_CLEANUP(!error);
        } catch (const std::filesystem::filesystem_error& error) {
            std::fprintf(stderr, "[FAIL] Removing isolated app data threw (error=%d).\n", error.code().value());
            QIQI_TEST_CHECK_CLEANUP(false);
        } catch (const std::bad_alloc&) {
            std::fputs("[FAIL] Removing isolated app data ran out of memory.\n", stderr);
            QIQI_TEST_CHECK_CLEANUP(false);
        }
    }

    ConfigTestEnvironment(const ConfigTestEnvironment&) = delete;
    ConfigTestEnvironment& operator=(const ConfigTestEnvironment&) = delete;
    ConfigTestEnvironment(ConfigTestEnvironment&&) = delete;
    ConfigTestEnvironment& operator=(ConfigTestEnvironment&&) = delete;

    const std::filesystem::path& AppDataDirectory() const noexcept { return appdata_directory_; }

private:
    const ConfigRegistryFixture registry_;
    const std::filesystem::path appdata_directory_;
    std::unique_ptr<wchar_t, decltype(&std::free)> previous_appdata_{nullptr, &std::free};
    std::optional<ScopedTestLocalAppData> test_local_;
};

} // namespace qiqi::test
