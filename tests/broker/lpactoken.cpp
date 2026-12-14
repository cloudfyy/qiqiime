// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lpactoken.h"
#include "common/platform/appcontainer.h"
#include "common/platform/fileutil.h"
#include "common/support.h"

#include <gsl/gsl>
#include <userenv.h>
#include <format>
#include <iostream>
#include <tuple>
#include <vector>

namespace qiqi::test {

ScopedKernelHandle CaptureLpacTestToken(const wchar_t* capability) {
    const auto moniker = std::format(L"QiQiIME.BrokerRelay.{}.{}", ::GetCurrentProcessId(), ::GetTickCount64());
    DerivedCapabilitySids derived(capability);
    std::vector<SID_AND_ATTRIBUTES> capabilities;
    if (capability) {
        const HRESULT result = derived.Build();
        if (FAILED(result) || derived.Capabilities().empty()) {
            std::cerr << "LPAC test capability derivation failed: 0x" << std::hex
                << (FAILED(result) ? result : E_UNEXPECTED) << '\n';
            return {};
        }
        for (const auto sid : derived.Capabilities()) capabilities.push_back({sid, SE_GROUP_ENABLED});
    }
    SECURITY_CAPABILITIES security{};
    security.Capabilities = capabilities.data();
    security.CapabilityCount = gsl::narrow_cast<DWORD>(capabilities.size());
    const auto image = GetModuleFilePath(nullptr);
    QIQI_TEST_CHECK(!image.empty());
    const HRESULT profile = ::CreateAppContainerProfile(moniker.c_str(), moniker.c_str(),
        L"QiQiIME isolated write relay test", security.Capabilities, security.CapabilityCount, &security.AppContainerSid);
    if (FAILED(profile)) {
        std::cerr << "LPAC test profile creation failed: 0x" << std::hex << profile << '\n';
        return {};
    }
    const auto cleanup = gsl::finally([&]() noexcept {
        ::FreeSid(security.AppContainerSid);
        const HRESULT removed = ::DeleteAppContainerProfile(moniker.c_str());
        if (FAILED(removed)) std::cerr << "LPAC test profile cleanup failed: 0x" << std::hex << removed << '\n';
        QIQI_TEST_CHECK(SUCCEEDED(removed));
    });

    constexpr DWORD kAttributeCount = 2;
    SIZE_T bytes = 0;
    std::ignore = ::InitializeProcThreadAttributeList(nullptr, kAttributeCount, 0, &bytes);
    const DWORD sizing_error = ::GetLastError();
    if (bytes == 0 || sizing_error != ERROR_INSUFFICIENT_BUFFER) {
        std::cerr << "LPAC test attribute list size failed: " << sizing_error << '\n';
        return {};
    }
    const ScopedLocalAlloc storage(::LocalAlloc(LMEM_FIXED, bytes));
    const auto attributes = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.Get());
    if (!storage || !::InitializeProcThreadAttributeList(attributes, kAttributeCount, 0, &bytes)) {
        std::cerr << "LPAC test attribute list allocation failed: " << ::GetLastError() << '\n';
        return {};
    }
    DWORD policy = PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT;
    const auto clear_attributes = gsl::finally([attributes]() noexcept { ::DeleteProcThreadAttributeList(attributes); });
    if (!::UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
            &security, sizeof(security), nullptr, nullptr) ||
        !::UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY,
            &policy, sizeof(policy), nullptr, nullptr)) {
        std::cerr << "LPAC test security attribute failed: " << ::GetLastError() << '\n';
        return {};
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION process{};
    const BOOL created = ::CreateProcessW(image.c_str(), nullptr, nullptr, nullptr, FALSE,
        EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr,
        &startup.StartupInfo, &process);
    if (!created) {
        std::cerr << "LPAC test process creation failed: " << ::GetLastError() << '\n';
        return {};
    }
    const ScopedKernelHandle child(process.hProcess);
    const ScopedKernelHandle thread(process.hThread);
    ScopedKernelHandle primary, caller;
    const bool copied = ::OpenProcessToken(child.Get(), TOKEN_DUPLICATE, primary.Put()) &&
        ::DuplicateTokenEx(primary.Get(), TOKEN_QUERY | TOKEN_IMPERSONATE, nullptr,
            SecurityImpersonation, TokenImpersonation, caller.Put());
    const DWORD token_error = copied ? ERROR_SUCCESS : ::GetLastError();
    // The child never executes; only the OS-created token is used by the test.
    QIQI_TEST_CHECK(::TerminateProcess(child.Get(), ERROR_PROCESS_ABORTED));
    constexpr DWORD kChildExitTimeoutMs = 5'000;
    QIQI_TEST_CHECK(::WaitForSingleObject(child.Get(), kChildExitTimeoutMs) == WAIT_OBJECT_0);
    if (!copied) {
        std::cerr << "LPAC test token query failed: " << token_error << '\n';
        return {};
    }
    return caller;
}

} // namespace qiqi::test
