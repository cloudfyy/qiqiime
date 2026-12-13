// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "probe.h"

#include <winrt/base.h>
#include <wrl/implements.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <string_view>
#include <thread>

namespace {

using namespace qiqi::host::activation;
using Microsoft::WRL::ComPtr;
constexpr auto kServerLifetime = std::chrono::minutes(5);

class Apartment final {
public:
    Apartment() { winrt::check_hresult(::CoInitializeEx(nullptr, COINIT_MULTITHREADED)); }
    ~Apartment() noexcept { ::CoUninitialize(); }
    Apartment(const Apartment&) = delete;
    Apartment& operator=(const Apartment&) = delete;
};

Reply CurrentProcess() {
    winrt::handle token;
    winrt::check_bool(::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, token.put()));
    struct {
        TOKEN_MANDATORY_LABEL label{};
        std::array<std::byte, SECURITY_MAX_SID_SIZE> storage{};
    } integrity;
    DWORD size = 0;
    winrt::check_bool(::GetTokenInformation(
        token.get(), TokenIntegrityLevel, &integrity, sizeof(integrity), &size));
    PSID sid = integrity.label.Label.Sid;
    winrt::check_hresult(sid && ::IsValidSid(sid) ? S_OK : E_UNEXPECTED);
    const BYTE count = *::GetSidSubAuthorityCount(sid);
    winrt::check_hresult(count != 0 ? S_OK : E_UNEXPECTED);
    TOKEN_ELEVATION elevation{};
    winrt::check_bool(::GetTokenInformation(
        token.get(), TokenElevation, &elevation, sizeof(elevation), &size));
    return Reply{
        .pid = ::GetCurrentProcessId(),
        .integrity_rid = *::GetSidSubAuthority(sid, count - 1u),
        .elevated = elevation.TokenIsElevated != 0,
    };
}

class Factory final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IClassFactory> {
public:
    explicit Factory(Reply reply) noexcept : reply_(reply) {}

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID iid, void** output) noexcept override {
        if (!output) return E_POINTER;
        *output = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        ComPtr<IStream> stream;
        HRESULT result = ::CreateStreamOnHGlobal(nullptr, TRUE, stream.GetAddressOf());
        if (FAILED(result)) return result;
        ULONG written = 0;
        result = stream->Write(&reply_, sizeof(reply_), &written);
        if (FAILED(result)) return result;
        if (written != sizeof(reply_)) return STG_E_WRITEFAULT;
        result = stream->Seek(LARGE_INTEGER{}, STREAM_SEEK_SET, nullptr);
        return FAILED(result) ? result : stream->QueryInterface(iid, output);
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override { return S_OK; }

private:
    const Reply reply_;
};

class Registration final {
public:
    explicit Registration(IClassFactory& factory) {
        winrt::check_hresult(::CoRegisterClassObject(
            kClassId, &factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &cookie_));
    }
    ~Registration() noexcept {
        const HRESULT result = ::CoRevokeClassObject(cookie_);
        if (FAILED(result)) {
            std::fwprintf(stderr, L"CoRevokeClassObject failed: 0x%08lX\n", static_cast<unsigned long>(result));
        }
    }
    Registration(const Registration&) = delete;
    Registration& operator=(const Registration&) = delete;

private:
    DWORD cookie_ = 0;
};

int Serve(const Reply& identity) {
    if (identity.elevated ||
        (identity.integrity_rid != SECURITY_MANDATORY_LOW_RID &&
         identity.integrity_rid != SECURITY_MANDATORY_MEDIUM_RID)) {
        std::fputs("Test server only runs unelevated at Low or Medium integrity.\n", stderr);
        return 1;
    }
    GUID app_id = kAppId;
    winrt::check_hresult(::CoInitializeSecurity(&app_id, 0, nullptr, nullptr, 0, 0, nullptr, EOAC_APPID, nullptr));
    const auto factory = Microsoft::WRL::Make<Factory>(identity);
    winrt::check_hresult(factory ? S_OK : E_OUTOFMEMORY);
    const Registration registration(*factory.Get());
    std::printf("Ready: server_pid=%lu; integrity_rid=%lu\n", identity.pid, identity.integrity_rid);
    std::fflush(stdout);
    std::this_thread::sleep_for(kServerLifetime);
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) try {
    if (argc != 2) {
        std::fputs("Usage: QiQiUwpActivationServer.exe --probe (or -Embedding from DCOM)\n", stderr);
        return 2;
    }
    const std::wstring_view mode(argv[1]);
    if (mode != L"--probe" && mode != L"-Embedding") {
        std::fputs("Unrecognized activation test mode.\n", stderr);
        return 2;
    }
    const auto identity = CurrentProcess();
    const Apartment apartment;
    if (mode == L"-Embedding") return Serve(identity);
    if (identity.elevated || identity.integrity_rid != SECURITY_MANDATORY_MEDIUM_RID) {
        std::fputs("Run --probe from a normal, unelevated Medium desktop terminal.\n", stderr);
        return 2;
    }
    const auto result = Probe();
    std::wprintf(L"%ls\n", FormatResult(result).c_str());
    if (result.create != S_OK || result.read != S_OK) return 1;
    if (result.server.integrity_rid != SECURITY_MANDATORY_MEDIUM_RID) {
        std::fputs("Desktop control did not reach a Medium server; stop the test server and retry.\n", stderr);
        return 1;
    }
    return 0;
} catch (const winrt::hresult_error& error) {
    std::fwprintf(stderr, L"Activation test failed: 0x%08lX\n",
        static_cast<unsigned long>(static_cast<HRESULT>(error.code())));
    return 1;
} catch (const std::bad_alloc&) {
    std::fputs("Activation test ran out of memory.\n", stderr);
    return 1;
}
