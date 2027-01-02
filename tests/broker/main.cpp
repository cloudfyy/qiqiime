// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lpactoken.h"
#include "common/config/cfgproto.h"
#include "broker/configstore.h"
#include "broker/datastore.h"
#include "broker/runtime.h"
#include "broker/security.h"
#include "broker/server.h"
#include "common/platform/appcontainer.h"
#include "common/support/comobj.h"
#include "common/config/config.h"
#include "common/platform/brokerctrl.h"
#include "common/platform/launchertask.h"
#include "common/config/configclient.h"
#include "common/config/configrpc.h"
#include "common/config/configwire.h"
#include "common/log/logger.h"
#include "common/support/RAII.h"
#include "common/support.h"
#include "common/configfixture.h"
#include "common/support/i18n.h"
#include "common/storage/datawire.h"
#include "common/support/dictcodec.h"
#include "common/support/wubicode.h"
#include "ime/engine/dictruntime.h"
#include "ime/engine/dictdetail.h"

#include <gsl/gsl>
#include <aclapi.h>
#include <sddl.h>
#include <taskschd.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <span>
#include <stdexcept>
#include <thread>
#include <vector>

namespace trace = qiqi::trace;

namespace qiqi {
std::atomic<long> g_com_object_count{0};
} // namespace qiqi

namespace qiqi::test {
int RunWriteProbe(std::span<wchar_t* const> args);
}

namespace {

using qiqi::QiQiConfig;
using qiqi::ImeSkinId;
using qiqi::DiscoverWindowsSearchPackageSids;
using qiqi::ScopedLocalAlloc;
using qiqi::ScopedRegKey;

namespace launcher_task = qiqi::config::launcher_task;

template <typename Target, typename Value>
HRESULT CaptureTaskValue(Target& target, const Value& value) noexcept {
    try {
#pragma warning(suppress : 26447) // The caught copy failure is returned as HRESULT.
        target = value;
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    }
}

struct RecordingLauncherTaskBackend final : launcher_task::Backend {
    enum class Call { Register, Find, Start, Disable, StopListener, StopTask, CountInstances, Remove };

    launcher_task::Request registered;
    std::wstring found_task_name;
    size_t mutations = 0;
    launcher_task::Operation last_mutation = launcher_task::Operation::Register;
    HRESULT mutation_hr = S_OK;
    HRESULT lookup_hr = S_OK;
    HRESULT start_hr = S_OK;
    HRESULT listener_hr = S_OK;
    HRESULT stop_hr = S_OK;
    HRESULT count_hr = S_OK;
    LONG running_count = 0;

    launcher_task::Result Register(const launcher_task::Request& request) noexcept override {
        const HRESULT result = CaptureTaskValue(registered, request);
        if (FAILED(result)) return {"capture-request", result};
        return {"register-task", RecordMutation(Call::Register, launcher_task::Operation::Register)};
    }
    HRESULT Find(std::wstring_view task_name) noexcept override {
        const HRESULT result = CaptureTaskValue(found_task_name, task_name);
        return Record(Call::Find, FAILED(result) ? result : lookup_hr);
    }
    HRESULT Start() noexcept override { return Record(Call::Start, start_hr); }
    HRESULT Disable() noexcept override {
        return RecordMutation(Call::Disable, launcher_task::Operation::Disable);
    }
    HRESULT StopListener() noexcept override { return Record(Call::StopListener, listener_hr); }
    HRESULT StopTask() noexcept override { return Record(Call::StopTask, stop_hr); }
    launcher_task::Result CountTaskInstances(LONG& count) noexcept override {
        count = running_count;
        return {"count-instances", Record(Call::CountInstances, count_hr)};
    }
    launcher_task::Result Remove(std::wstring_view) noexcept override {
        return {"delete-task", RecordMutation(Call::Remove, launcher_task::Operation::Remove)};
    }

    void ClearCalls() noexcept { call_count_ = 0; }
    bool SawCalls(std::initializer_list<Call> expected) const {
        return std::ranges::equal(std::span(calls_).first(call_count_), expected);
    }

private:
    HRESULT Record(Call call, HRESULT result) noexcept {
        if (call_count_ == calls_.size()) return E_UNEXPECTED;
        std::span(calls_).subspan(call_count_, 1).front() = call;
        ++call_count_;
        return result;
    }

    HRESULT RecordMutation(Call call, launcher_task::Operation operation) noexcept {
        last_mutation = operation;
        ++mutations;
        return Record(call, mutation_hr);
    }

    std::array<Call, 16> calls_{};
    size_t call_count_ = 0;
};

[[noreturn]] void ThrowTaskAcceptance(
    std::string_view operation,
    HRESULT result) {
    throw std::runtime_error(
        std::format(
            "{} failed (hr=0x{:08X})",
            operation,
            gsl::narrow_cast<
                unsigned long>(
                result)));
}

void RequireTaskAcceptance(
    HRESULT result,
    std::string_view operation) {
    if (FAILED(result)) {
        ThrowTaskAcceptance(
            operation,
            result);
    }
}

std::wstring_view TaskBstrValue(
    BSTR value) noexcept {
    return value
        ? std::wstring_view(
            value,
            ::SysStringLen(
                value))
        : std::wstring_view{};
}

bool TaskUserMatchesSid(
    std::wstring_view task_user,
    PSID expected_sid) {
    if (task_user.empty() ||
        !expected_sid) {
        return false;
    }
    const std::wstring
        account(task_user);
    PSID parsed_sid = nullptr;
    if (::ConvertStringSidToSidW(
            account.c_str(),
            &parsed_sid)) {
        const qiqi::
            ScopedLocalAlloc
                sid_owner(
                    parsed_sid);
        return ::EqualSid(
            expected_sid,
            parsed_sid) !=
            FALSE;
    }

    DWORD sid_size = 0;
    DWORD domain_size = 0;
    SID_NAME_USE use =
        SidTypeUnknown;
    ::SetLastError(
        ERROR_SUCCESS);
    if (::LookupAccountNameW(
            nullptr,
            account.c_str(),
            nullptr,
            &sid_size,
            nullptr,
            &domain_size,
            &use) ||
        ::GetLastError() !=
            ERROR_INSUFFICIENT_BUFFER) {
        return false;
    }
    std::vector<BYTE> sid_bytes(
        sid_size);
    std::vector<wchar_t> domain(
        domain_size);
    if (!::LookupAccountNameW(
            nullptr,
            account.c_str(),
            sid_bytes.data(),
            &sid_size,
            domain.data(),
            &domain_size,
            &use)) {
        return false;
    }
    return ::IsValidSid(
               sid_bytes.data()) &&
        ::EqualSid(
            expected_sid,
            sid_bytes.data()) !=
            FALSE;
}

void CheckEqual(
    const QiQiConfig& expected,
    const QiQiConfig& actual) {
    qiqi::ForEachConfigField(
        [&](const auto& field) {
            QIQI_TEST_CHECK(
                field.Value(expected) ==
                field.Value(actual));
        });
    QIQI_TEST_CHECK(
        expected.candidate_font_family ==
        actual.candidate_font_family);
    QIQI_TEST_CHECK(
        expected.primary_dict_path ==
        actual.primary_dict_path);
    QIQI_TEST_CHECK(
        expected.user_dict_path ==
        actual.user_dict_path);
}

class TestServerSecurity final : public qiqi::ComObjectBase<TestServerSecurity, IServerSecurity> {
public:
    TestServerSecurity(HRESULT revert_result, HANDLE caller_token) noexcept
        : revert_result_(revert_result), caller_token_(caller_token) {}

    STDMETHODIMP QueryBlanket(DWORD*, DWORD*, OLECHAR**, DWORD*, DWORD*, RPC_AUTHZ_HANDLE*, DWORD*) noexcept override {
        return E_NOTIMPL;
    }

    STDMETHODIMP ImpersonateClient() noexcept override {
        const BOOL impersonated = caller_token_
            ? ::SetThreadToken(nullptr, caller_token_)
            : ::ImpersonateSelf(SecurityImpersonation);
        if (!impersonated) return qiqi::LastErrorToHResult();
        impersonating_ = true;
        return S_OK;
    }

    STDMETHODIMP RevertToSelf() noexcept override {
        if (!::RevertToSelf()) return HRESULT_FROM_WIN32(::GetLastError());
        impersonating_ = false;
        return revert_result_;
    }

    STDMETHODIMP_(BOOL) IsImpersonating() noexcept override { return impersonating_ ? TRUE : FALSE; }

private:
    HRESULT revert_result_;
    HANDLE caller_token_;
    bool impersonating_ = false;
};

void WithTestCaller(HRESULT revert_result, HANDLE token, const auto& check) {
    const auto security = qiqi::MakeComObject<TestServerSecurity>(revert_result, token);
    QIQI_TEST_CHECK(security);
    IUnknown* previous = nullptr;
    QIQI_TEST_CHECK(::CoSwitchCallContext(security.Get(), &previous) == S_OK);
    const auto restore = gsl::finally([&]() noexcept {
        IUnknown* current = nullptr;
        QIQI_TEST_CHECK(::CoSwitchCallContext(previous, &current) == S_OK);
        QIQI_TEST_CHECK(current == static_cast<IServerSecurity*>(security.Get()));
    });
    check();
    QIQI_TEST_CHECK(!security->IsImpersonating());
}

void CheckCallerReversion(const std::wstring& subkey) {
    const qiqi::ScopedComInitialization com(COINIT_MULTITHREADED);
    QIQI_TEST_CHECK(SUCCEEDED(com.Result()));
    const qiqi::broker::Runtime runtime(subkey);
    for (const HRESULT status : {S_OK, E_UNEXPECTED}) {
        WithTestCaller(status, nullptr, [&] {
            QIQI_TEST_CHECK(runtime.ValidateCaller(qiqi::broker::CallerAccess::Mutation) == status);
        });
    }
}

void CheckCallerSecurityPolicy() {
    using qiqi::broker::CallerAccess;
    using qiqi::broker::CallerIdentity;
    using qiqi::broker::IsCallerIdentityAllowed;

    QIQI_TEST_CHECK(
        IsCallerIdentityAllowed(
            CallerAccess::Read,
            CallerIdentity{
                .user_match = true,
                .session_match = true,
                .app_container = false,
            }));
    QIQI_TEST_CHECK(
        IsCallerIdentityAllowed(
            CallerAccess::Mutation,
            CallerIdentity{
                .user_match = true,
                .session_match = true,
                .app_container = false,
            }));
    QIQI_TEST_CHECK(
        IsCallerIdentityAllowed(
            CallerAccess::Read,
            CallerIdentity{
                .user_match = true,
                .session_match = false,
                .app_container = true,
            }));
    QIQI_TEST_CHECK(
        IsCallerIdentityAllowed(
            CallerAccess::Mutation,
            CallerIdentity{
                .user_match = true,
                .session_match = true,
                .app_container = true,
            }));
    QIQI_TEST_CHECK(
        IsCallerIdentityAllowed(
            CallerAccess::Mutation,
            CallerIdentity{
                .user_match = true,
                .session_match = false,
                .app_container = true,
            }));
    QIQI_TEST_CHECK(
        !IsCallerIdentityAllowed(
            CallerAccess::Mutation,
            CallerIdentity{
                .user_match = true,
                .session_match = false,
                .app_container = false,
            }));
    QIQI_TEST_CHECK(
        !IsCallerIdentityAllowed(
            CallerAccess::Read,
            CallerIdentity{
                .user_match = false,
                .session_match = true,
                .app_container = true,
            }));

    constexpr CallerIdentity container_with_com{true, true, true, true};
    QIQI_TEST_CHECK(IsCallerIdentityAllowed(CallerAccess::SubmitWrite, container_with_com));
    auto denied = container_with_com;
    denied.user_match = false;
    QIQI_TEST_CHECK(!IsCallerIdentityAllowed(CallerAccess::SubmitWrite, denied));
    denied = container_with_com;
    denied.session_match = false;
    QIQI_TEST_CHECK(!IsCallerIdentityAllowed(CallerAccess::SubmitWrite, denied));
}

void CheckReaderInterface(qiqi::broker::Runtime& reader, uint64_t revision) {
    const auto factory = qiqi::broker::CreateConfigBrokerFactory(reader);
    QIQI_TEST_CHECK(factory);
    Microsoft::WRL::ComPtr<IQiQiDataBroker> data;
    QIQI_TEST_CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(data.GetAddressOf())) == E_NOINTERFACE);
    QIQI_TEST_CHECK(!data);

    Microsoft::WRL::ComPtr<IQiQiConfigBroker> config;
    QIQI_TEST_CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(config.GetAddressOf())) == S_OK);
    QIQI_TEST_CHECK(config);
    auto request_trace = trace::CreateContext();
    trace::Result result_trace;
    ULONG size = 0;
    byte* raw = nullptr;
    QIQI_TEST_CHECK(config->Reset(revision, &request_trace, &size, &raw, &result_trace) == E_ACCESSDENIED);
    QIQI_TEST_CHECK(size == 0 && raw == nullptr);
}

void CheckBrokerHandoffPolicy() {
    using qiqi::config::BrokerHandoffReason;
    using qiqi::config::
        kBrokerMutationHandoffRequired;
    using qiqi::config::
        SelectBrokerHandoff;

    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            true,
            kBrokerMutationHandoffRequired,
            false,
            false) ==
        BrokerHandoffReason::
            MutationRequired);
    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            false,
            kBrokerMutationHandoffRequired,
            false,
            false) ==
        BrokerHandoffReason::None);
    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            false,
            REGDB_E_CLASSNOTREG,
            false,
            false) ==
        BrokerHandoffReason::
            ActivationUnavailable);
    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            true,
            REGDB_E_CLASSNOTREG,
            false,
            false) ==
        BrokerHandoffReason::
            ActivationUnavailable);
    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            true,
            kBrokerMutationHandoffRequired,
            true,
            false) ==
        BrokerHandoffReason::None);
    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            true,
            kBrokerMutationHandoffRequired,
            false,
            true) ==
        BrokerHandoffReason::None);
    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            false,
            REGDB_E_CLASSNOTREG,
            true,
            false) ==
        BrokerHandoffReason::None);
    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            false,
            REGDB_E_CLASSNOTREG,
            false,
            true) ==
        BrokerHandoffReason::None);
    QIQI_TEST_CHECK(
        SelectBrokerHandoff(
            false,
            E_ACCESSDENIED,
            false,
            false) ==
        BrokerHandoffReason::None);
}

void CheckBrokerWriteWakeStartupGrace(
    std::wstring_view subkey) {
    const std::wstring wake_name =
        qiqi::config::
            BrokerSessionObjectName(
                qiqi::config::
                    kBrokerWriteWakeSignal,
                subkey);
    HANDLE delayed_event = nullptr;
    std::jthread creator(
        [&delayed_event,
         &wake_name]() {
            ::Sleep(75);
            delayed_event =
                ::CreateEventW(
                    nullptr,
                    TRUE,
                    FALSE,
                    wake_name.c_str());
        });
    QIQI_TEST_CHECK(
        qiqi::config::
                SignalBrokerWriteWakeWithStartupGrace(
                    subkey,
                    1'000) ==
            S_OK);
    creator.join();
    const qiqi::ScopedKernelHandle
        wake(delayed_event);
    QIQI_TEST_CHECK(wake);
    QIQI_TEST_CHECK(
        ::WaitForSingleObject(
            wake.Get(),
            0) ==
        WAIT_OBJECT_0);

    const std::wstring missing_subkey =
        std::wstring(subkey) +
        L"_Missing";
    QIQI_TEST_CHECK(
        qiqi::config::
                SignalBrokerWriteWakeWithStartupGrace(
                    missing_subkey,
                    75) ==
        HRESULT_FROM_WIN32(
            ERROR_FILE_NOT_FOUND));
}

void CheckBrokerHandoffReleasesMutex(std::wstring_view subkey) {
    const auto handoff_name = qiqi::config::BrokerSessionObjectName(L"ConfigBrokerHandoff", subkey);
    const auto writable_name = qiqi::config::BrokerSessionObjectName(L"ConfigBrokerWritable", subkey);
    const qiqi::ScopedKernelHandle handoff(::CreateMutexW(nullptr, FALSE, handoff_name.c_str()));
    const qiqi::ScopedKernelHandle writable(::CreateEventW(nullptr, TRUE, TRUE, writable_name.c_str()));
    QIQI_TEST_CHECK(handoff && writable);
    QIQI_TEST_CHECK(qiqi::config::RequestBrokerHandoff(subkey) == S_OK);
    const std::jthread waiter([handle = handoff.Get()] {
        QIQI_TEST_CHECK(::WaitForSingleObject(handle, 0) == WAIT_OBJECT_0);
        QIQI_TEST_CHECK(::ReleaseMutex(handle));
    });
}

void CheckWindowsSearchPackageAccess(
    const std::wstring& subkey) {
    std::vector<std::wstring> sid_texts;
    QIQI_TEST_CHECK(
        SUCCEEDED(
            DiscoverWindowsSearchPackageSids(
                sid_texts)));
    if (sid_texts.empty()) {
        return;
    }

    std::vector<std::wstring> key_paths{
        subkey};
    for (size_t key_index = 0;
         key_index < key_paths.size();
         ++key_index) {
        const std::wstring key_path =
            key_paths.at(key_index);
        ScopedRegKey key;
        const LSTATUS open_error =
            ::RegOpenKeyExW(
                HKEY_CURRENT_USER,
                key_path.c_str(),
                0,
                KEY_READ |
                    READ_CONTROL,
                key.Put());
        if (open_error !=
            ERROR_SUCCESS) {
            std::wcerr
                << L"Opening Search package "
                   "registry key failed: key="
                << key_path
                << L" error="
                << open_error
                << L"\n";
        }
        QIQI_TEST_CHECK(
            open_error ==
            ERROR_SUCCESS);
        PACL dacl = nullptr;
        PSECURITY_DESCRIPTOR raw = nullptr;
        QIQI_TEST_CHECK(
            ::GetSecurityInfo(
                key.Get(),
                SE_REGISTRY_KEY,
                DACL_SECURITY_INFORMATION,
                nullptr,
                nullptr,
                &dacl,
                nullptr,
                &raw) ==
            ERROR_SUCCESS);
        const ScopedLocalAlloc
            descriptor_owner(raw);
        PEXPLICIT_ACCESS_W entries =
            nullptr;
        ULONG entry_count = 0;
        QIQI_TEST_CHECK(
            ::GetExplicitEntriesFromAclW(
                dacl,
                &entry_count,
                &entries) ==
            ERROR_SUCCESS);
        QIQI_TEST_CHECK(
            entries != nullptr);
        const ScopedLocalAlloc
            entries_owner(entries);
        const std::span<
            const EXPLICIT_ACCESS_W>
            access_entries(
                entries,
                gsl::narrow_cast<
                    size_t>(
                    entry_count));
        for (const auto& sid_text :
             sid_texts) {
            PSID expected = nullptr;
            QIQI_TEST_CHECK(
                ::ConvertStringSidToSidW(
                    sid_text.c_str(),
                    &expected));
            const ScopedLocalAlloc
                expected_owner(expected);
            bool found = false;
            for (const auto& entry :
                 access_entries) {
                if (entry.grfAccessMode ==
                        GRANT_ACCESS &&
                    entry.Trustee
                            .TrusteeForm ==
                        TRUSTEE_IS_SID &&
                    ::EqualSid(
                        expected,
                        entry.Trustee
                            .ptstrName) &&
                    (entry
                         .grfAccessPermissions &
                     KEY_READ) ==
                        KEY_READ) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                std::wcerr
                    << L"Missing Search package "
                       "registry read access: sid="
                    << sid_text
                    << L" key="
                    << key_path
                    << L"\n";
            }
            QIQI_TEST_CHECK(found);
        }

        for (DWORD child_index = 0;;) {
            std::array<wchar_t, 256>
                child_name{};
            DWORD child_length =
                gsl::narrow_cast<DWORD>(
                    child_name.size());
            const LSTATUS enumerate =
                ::RegEnumKeyExW(
                    key.Get(),
                    child_index,
                    child_name.data(),
                    &child_length,
                    nullptr,
                    nullptr,
                    nullptr,
                    nullptr);
            if (enumerate ==
                ERROR_NO_MORE_ITEMS) {
                break;
            }
            QIQI_TEST_CHECK(
                enumerate ==
                ERROR_SUCCESS);
            key_paths.push_back(
                key_path + L"\\" +
                child_name.data());
            ++child_index;
        }
    }
}

void CheckLauncherTaskRequests() {
    const auto executable = qiqi::GetModuleFilePath(nullptr);
    QIQI_TEST_CHECK(executable.is_absolute() && std::filesystem::is_regular_file(executable));
    constexpr std::wstring_view task_name = L"QiQiIMEBrokerLauncher-Test";
    RecordingLauncherTaskBackend backend;
    using launcher_task::Operation;

    QIQI_TEST_CHECK(launcher_task::Sync(true, executable, task_name, &backend) == S_OK);
    QIQI_TEST_CHECK(backend.mutations == 1 && backend.last_mutation == Operation::Register);
    QIQI_TEST_CHECK(backend.registered.executable == executable);
    QIQI_TEST_CHECK(backend.registered.working_directory == executable.parent_path());
    QIQI_TEST_CHECK(backend.registered.task_name == task_name);
    QIQI_TEST_CHECK(backend.registered.user_sid.starts_with(L"S-1-"));

    QIQI_TEST_CHECK(launcher_task::Sync(false, {}, task_name, &backend) == S_OK);
    QIQI_TEST_CHECK(backend.mutations == 2 && backend.last_mutation == Operation::Disable);
    QIQI_TEST_CHECK(backend.found_task_name == task_name);
    QIQI_TEST_CHECK(launcher_task::Run(Operation::Remove, {}, task_name, &backend) == S_OK);
    QIQI_TEST_CHECK(backend.mutations == 3 && backend.last_mutation == Operation::Remove);

    RecordingLauncherTaskBackend other;
    QIQI_TEST_CHECK(launcher_task::Sync(false, {}, {}, &other) == S_OK);
    QIQI_TEST_CHECK(other.mutations == 1 && other.last_mutation == Operation::Disable);
    QIQI_TEST_CHECK(other.found_task_name ==
        std::wstring(qiqi::config::kBrokerLauncherTaskNamePrefix) + backend.registered.user_sid);
    QIQI_TEST_CHECK(backend.mutations == 3 && backend.last_mutation == Operation::Remove);

    backend.mutation_hr = E_ACCESSDENIED;
    {
        static thread_local bool saw_register_failure = false;
        static thread_local bool saw_prepare_failure = false;
        saw_register_failure = false;
        saw_prepare_failure = false;
        qiqi::log::SetExternalLogWriter([](qiqi::log::Level level, std::string_view message,
                                          const qiqi::log::LogContext& context) noexcept {
            if (level != qiqi::log::Level::warn || context.keyword != qiqi::log::Keyword::Config) return;
            if (message.contains("LauncherTask(operation=register, stage=register-task, hr=0x80070005)"))
                saw_register_failure = true;
            if (message.contains("LauncherTask(operation=register, stage=prepare-request, hr=0x80070057)"))
                saw_prepare_failure = true;
        });
        const auto restore_log_writer = gsl::finally([]() noexcept {
            qiqi::log::SetExternalLogWriter(nullptr);
        });
        QIQI_TEST_CHECK(launcher_task::Sync(true, executable, task_name, &backend) == E_ACCESSDENIED);
        QIQI_TEST_CHECK(launcher_task::Sync(true, L"relative.exe", task_name, &backend) == E_INVALIDARG);
        QIQI_TEST_CHECK(saw_register_failure && saw_prepare_failure);
    }
    QIQI_TEST_CHECK(launcher_task::Sync(false, {}, L"nested\\task", &backend) == E_INVALIDARG);
    QIQI_TEST_CHECK(backend.mutations == 4);
}

void CheckLauncherTaskLookupPolicy() {
    using launcher_task::Operation;
    using Call = RecordingLauncherTaskBackend::Call;
    RecordingLauncherTaskBackend backend;
    const auto run = [&](Operation operation) {
        backend.ClearCalls();
        return launcher_task::Run(operation, {}, L"LookupPolicy", &backend);
    };

    constexpr HRESULT missing = HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    backend.lookup_hr = missing;
    QIQI_TEST_CHECK(run(Operation::Start) == missing && backend.SawCalls({Call::Find}));
    QIQI_TEST_CHECK(run(Operation::Disable) == S_OK && backend.SawCalls({Call::Find}));
    QIQI_TEST_CHECK(run(Operation::Remove) == S_OK && backend.SawCalls({Call::Find}));
    backend.listener_hr = S_FALSE;
    QIQI_TEST_CHECK(run(Operation::Suspend) == S_FALSE && backend.SawCalls({Call::Find, Call::StopListener}));

    backend.lookup_hr = E_ACCESSDENIED;
    QIQI_TEST_CHECK(run(Operation::Suspend) == E_ACCESSDENIED && backend.SawCalls({Call::Find}));
    QIQI_TEST_CHECK(run(static_cast<Operation>(-1)) == E_INVALIDARG && backend.SawCalls({}));

    backend.lookup_hr = S_OK;
    backend.mutation_hr = HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    QIQI_TEST_CHECK(run(Operation::Remove) == S_OK && backend.SawCalls({Call::Find, Call::Remove}));
    backend.start_hr = SCHED_E_TASK_DISABLED;
    QIQI_TEST_CHECK(run(Operation::Start) == SCHED_E_TASK_DISABLED && backend.SawCalls({Call::Find, Call::Start}));
}

void CheckLauncherTaskSuspension() {
    using Call = RecordingLauncherTaskBackend::Call;
    RecordingLauncherTaskBackend backend;
    const auto suspend = [&] {
        backend.ClearCalls();
        return launcher_task::Run(launcher_task::Operation::Suspend, {}, L"SuspendPolicy", &backend);
    };

    backend.mutation_hr = E_ACCESSDENIED;
    QIQI_TEST_CHECK(suspend() == E_ACCESSDENIED && backend.SawCalls({Call::Find, Call::Disable}));

    backend.mutation_hr = S_OK;
    backend.listener_hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    QIQI_TEST_CHECK(suspend() == backend.listener_hr &&
        backend.SawCalls({Call::Find, Call::Disable, Call::StopListener}));

    backend.listener_hr = S_OK;
    backend.stop_hr = SCHED_E_TASK_NOT_RUNNING;
    QIQI_TEST_CHECK(suspend() == S_OK && backend.SawCalls({Call::Find, Call::Disable, Call::StopListener, Call::StopTask}));

    const std::initializer_list<Call> drain{Call::Find, Call::Disable, Call::StopListener, Call::StopTask,
        Call::CountInstances};
    backend.stop_hr = S_FALSE;
    QIQI_TEST_CHECK(suspend() == S_OK && backend.SawCalls(drain));
    backend.running_count = 1;
    QIQI_TEST_CHECK(suspend() == E_ACCESSDENIED && backend.SawCalls(drain));
    backend.count_hr = E_ABORT;
    QIQI_TEST_CHECK(suspend() == E_ABORT && backend.SawCalls(drain));
}

void CheckLegacyLauncherRunMigration(const std::wstring& root) {
    const auto settings = root + L"\\OptInSettings";
    const auto run = root + L"\\OptInRun";
    constexpr std::wstring_view long_prefix =
        L"C:\\QiQi Launcher fixture\\";
    const std::filesystem::path
        executable(
            std::wstring(
                300,
                L'a')
                .insert(
                    0,
                    long_prefix) +
            std::wstring(
                qiqi::config::
                    kBrokerLauncherExecutable));
    const qiqi::LauncherLogonRegistration logon{executable, run.c_str()};
    bool enabled = true;
    QIQI_TEST_CHECK(qiqi::ReadRestrictedAppPersistence(enabled, settings.c_str()) == S_OK && !enabled);
    qiqi::QiQiConfig config;
    QIQI_TEST_CHECK(qiqi::SaveConfigToRegistryResult(config, settings.c_str(), nullptr, nullptr, &logon) == S_OK);

    const auto seed_legacy_run =
        [&]() {
            qiqi::ScopedRegKey key;
            QIQI_TEST_CHECK(
                ::RegCreateKeyExW(
                    HKEY_CURRENT_USER,
                    run.c_str(),
                    0,
                    nullptr,
                    REG_OPTION_NON_VOLATILE,
                    KEY_READ |
                        KEY_WRITE,
                    nullptr,
                    key.Put(),
                    nullptr) ==
                ERROR_SUCCESS);
            QIQI_TEST_CHECK(
                qiqi::
                    WriteRegistryStringResult(
                        key.Get(),
                        qiqi::
                            kLauncherRunValue,
                        L"legacy") ==
                S_OK);
            QIQI_TEST_CHECK(
                qiqi::
                    WriteRegistryStringResult(
                        key.Get(),
                        L"OtherProgram",
                        L"keep") ==
                S_OK);
        };

    seed_legacy_run();
    QIQI_TEST_CHECK(
        qiqi::SaveConfigToRegistryResult(
            config,
            settings.c_str(),
            nullptr,
            nullptr,
            &logon) ==
        S_OK);
    qiqi::ScopedRegKey key;
    QIQI_TEST_CHECK(
        qiqi::OpenConfigRegistryKeyResult(
            key.Put(),
            KEY_QUERY_VALUE,
            run.c_str()) ==
        S_OK);
    std::wstring command;
    QIQI_TEST_CHECK(
        qiqi::ReadRegistryStringResult(
            key.Get(),
            qiqi::kLauncherRunValue,
            command) ==
        HRESULT_FROM_WIN32(
            ERROR_FILE_NOT_FOUND));
    QIQI_TEST_CHECK(
        qiqi::ReadRegistryStringResult(
            key.Get(),
            L"OtherProgram",
            command) ==
            S_OK &&
        command == L"keep");
    key.Reset();

    config.restricted_app_persistence = true;
    const qiqi::LauncherLogonRegistration invalid{
        executable,
        nullptr};
    QIQI_TEST_CHECK(qiqi::SaveConfigToRegistryResult(config, settings.c_str(), nullptr, nullptr, &invalid) == E_INVALIDARG);
    QIQI_TEST_CHECK(
        qiqi::ReadRestrictedAppPersistence(
            enabled,
            settings.c_str()) ==
            S_OK &&
        !enabled);
    QIQI_TEST_CHECK(qiqi::SaveConfigToRegistryResult(config, settings.c_str(), nullptr, nullptr, &logon) == S_OK);
    QIQI_TEST_CHECK(qiqi::ReadRestrictedAppPersistence(enabled, settings.c_str()) == S_OK && enabled);
    QIQI_TEST_CHECK(
        qiqi::OpenConfigRegistryKeyResult(
            key.Put(),
            KEY_QUERY_VALUE,
            run.c_str()) ==
        S_OK);
    QIQI_TEST_CHECK(qiqi::ReadRegistryStringResult(key.Get(), qiqi::kLauncherRunValue, command) ==
        HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));

    seed_legacy_run();
    config.restricted_app_persistence = false;
    QIQI_TEST_CHECK(qiqi::SaveConfigToRegistryResult(config, settings.c_str(), nullptr, nullptr, &logon) == S_OK);
    QIQI_TEST_CHECK(qiqi::ReadRestrictedAppPersistence(enabled, settings.c_str()) == S_OK && !enabled);
    QIQI_TEST_CHECK(qiqi::OpenConfigRegistryKeyResult(key.Put(), KEY_QUERY_VALUE, run.c_str()) == S_OK);
    QIQI_TEST_CHECK(qiqi::ReadRegistryStringResult(key.Get(), qiqi::kLauncherRunValue, command) ==
        HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    QIQI_TEST_CHECK(qiqi::ReadRegistryStringResult(key.Get(), L"OtherProgram", command) == S_OK && command == L"keep");

    qiqi::ScopedRegKey settings_key;
    QIQI_TEST_CHECK(qiqi::OpenConfigRegistryKeyResult(settings_key.Put(), KEY_READ | KEY_WRITE, settings.c_str()) == S_OK);
    constexpr auto exhausted = (std::numeric_limits<uint64_t>::max)();
    const auto revision_bytes = std::bit_cast<std::array<BYTE, sizeof(exhausted)>>(exhausted);
    QIQI_TEST_CHECK(::RegSetValueExW(settings_key.Get(), L"ConfigSequence", 0, REG_QWORD, revision_bytes.data(),
        gsl::narrow_cast<DWORD>(revision_bytes.size())) == ERROR_SUCCESS);
    config.restricted_app_persistence = true;
    seed_legacy_run();
    const auto assert_save_rejected = [&](HRESULT expected) {
        QIQI_TEST_CHECK(qiqi::SaveConfigToRegistryResult(config, settings.c_str(), nullptr, nullptr, &logon) == expected);
        QIQI_TEST_CHECK(qiqi::ReadRestrictedAppPersistence(enabled, settings.c_str()) == S_OK && !enabled);
        QIQI_TEST_CHECK(
            qiqi::ReadRegistryStringResult(
                key.Get(),
                qiqi::
                    kLauncherRunValue,
                command) ==
                S_OK &&
            command == L"legacy");
    };
    assert_save_rejected(HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW));
    QIQI_TEST_CHECK(qiqi::QueryRegistryConfigSequence(settings.c_str()) == exhausted);

    constexpr DWORD wrong_type_revision = 42;
    QIQI_TEST_CHECK(qiqi::WriteRegistryDwordResult(settings_key.Get(), L"ConfigSequence", wrong_type_revision) == S_OK);
    assert_save_rejected(HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    qiqi::broker::ConfigStore store(settings);
    qiqi::config::Snapshot snapshot;
    QIQI_TEST_CHECK(store.Read(snapshot) == HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    DWORD preserved = 0;
    QIQI_TEST_CHECK(qiqi::ReadRegistryDwordResult(settings_key.Get(), L"ConfigSequence", preserved) == S_OK &&
        preserved == wrong_type_revision);
}

void CheckConfigStoreLauncherLifecycle(
    const std::wstring& root) {
    const std::wstring settings =
        root + L"\\LifecycleSettings";
    RecordingLauncherTaskBackend backend;
    using launcher_task::Operation;
    qiqi::broker::ConfigStore store(settings, {
        .executable = qiqi::GetModuleFilePath(nullptr),
        .legacy_run_subkey = root + L"\\LifecycleRun",
        .task_backend = backend,
    });
    qiqi::config::Snapshot snapshot;
    QIQI_TEST_CHECK(
        store.Initialize(
            snapshot) ==
        S_OK);
    const auto context =
        qiqi::trace::
            CreateContext();
    GUID activity{};
    QIQI_TEST_CHECK(
        ::CoCreateGuid(
            &activity) ==
        S_OK);
    QiQiConfig enabled =
        snapshot.value;
    enabled
        .restricted_app_persistence =
            true;
    const HRESULT enabled_result =
        store.Save(
            snapshot.revision,
            enabled,
            context,
            activity,
            snapshot,
            true);
    if (FAILED(enabled_result)) {
        std::cerr
            << "Launcher task lifecycle "
               "enable save failed: 0x"
            << std::hex
            << gsl::narrow_cast<
                unsigned long>(
                enabled_result)
            << std::dec
            << '\n';
    }
    QIQI_TEST_CHECK(
        enabled_result == S_OK);
    QIQI_TEST_CHECK(backend.mutations == 1 && backend.last_mutation == Operation::Register);
    bool persistence = false;
    QIQI_TEST_CHECK(
        qiqi::
            ReadRestrictedAppPersistence(
                persistence,
                settings.c_str()) ==
            S_OK &&
        persistence);

    QiQiConfig unrelated_save =
        snapshot.value;
    unrelated_save.page_size =
        unrelated_save.page_size ==
                5
            ? 6
            : 5;
    QIQI_TEST_CHECK(
        store.Save(
            snapshot.revision,
            unrelated_save,
            context,
            activity,
            snapshot,
            true) ==
        S_OK);
    QIQI_TEST_CHECK(backend.mutations == 1);

    QiQiConfig disabled =
        snapshot.value;
    disabled
        .restricted_app_persistence =
            false;
    backend.mutation_hr = E_ACCESSDENIED;
    QIQI_TEST_CHECK(
        store.Save(
            snapshot.revision,
            disabled,
            context,
            activity,
            snapshot,
            true) ==
        E_ACCESSDENIED);
    QIQI_TEST_CHECK(backend.mutations == 2 && backend.last_mutation == Operation::Disable);
    QIQI_TEST_CHECK(
        qiqi::
            ReadRestrictedAppPersistence(
                persistence,
                settings.c_str()) ==
            S_OK &&
        persistence);

    backend.mutation_hr = S_OK;
    QIQI_TEST_CHECK(
        store.Save(
            snapshot.revision,
            disabled,
            context,
            activity,
            snapshot,
            true) ==
        S_OK);
    QIQI_TEST_CHECK(backend.mutations == 3 && backend.last_mutation == Operation::Disable);
    QIQI_TEST_CHECK(
        qiqi::
            ReadRestrictedAppPersistence(
                persistence,
                settings.c_str()) ==
            S_OK &&
        !persistence);

    qiqi::ScopedRegKey settings_key;
    QIQI_TEST_CHECK(
        qiqi::
            OpenConfigRegistryKeyResult(
                settings_key
                    .Put(),
                KEY_WRITE,
                settings.c_str()) ==
        S_OK);
    constexpr auto exhausted =
        (std::numeric_limits<
            uint64_t>::max)();
    const auto exhausted_bytes =
        std::bit_cast<
            std::array<
                BYTE,
                sizeof(exhausted)>>(
            exhausted);
    QIQI_TEST_CHECK(
        ::RegSetValueExW(
            settings_key.Get(),
            L"ConfigSequence",
            0,
            REG_QWORD,
            exhausted_bytes
                .data(),
            gsl::narrow_cast<
                DWORD>(
                exhausted_bytes
                    .size())) ==
        ERROR_SUCCESS);
    backend.mutations = 0;
    QIQI_TEST_CHECK(
        store.Save(
            exhausted,
            enabled,
            context,
            activity,
            snapshot,
            true) ==
        HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW));
    QIQI_TEST_CHECK(backend.mutations == 2 && backend.last_mutation == Operation::Disable);
    QIQI_TEST_CHECK(
        qiqi::
            ReadRestrictedAppPersistence(
                persistence,
                settings.c_str()) ==
            S_OK &&
        !persistence);
    QIQI_TEST_CHECK(
        qiqi::
            QueryRegistryConfigSequence(
                settings.c_str()) ==
        exhausted);
}

void VerifyLauncherScheduledTask(
    IRegisteredTask* registered,
    const std::filesystem::path&
        executable,
    PSID expected_user_sid) {
    if (!registered) {
        ThrowTaskAcceptance(
            "Task object",
            E_POINTER);
    }
    VARIANT_BOOL enabled =
        VARIANT_FALSE;
    RequireTaskAcceptance(
        registered->get_Enabled(
            &enabled),
        "Task enabled");
    if (enabled !=
        VARIANT_TRUE) {
        throw std::runtime_error(
            "Scheduled task is "
            "disabled");
    }

    Microsoft::WRL::ComPtr<
        ITaskDefinition>
        definition;
    RequireTaskAcceptance(
        registered->get_Definition(
            definition
                .GetAddressOf()),
        "Task definition");

    Microsoft::WRL::ComPtr<
        IRegistrationInfo>
        registration_info;
    RequireTaskAcceptance(
        definition->get_RegistrationInfo(
            registration_info
                .GetAddressOf()),
        "Task registration info");
    qiqi::ScopedBstr author;
    RequireTaskAcceptance(registration_info->get_Author(author.Put()), "Task author");
    if (TaskBstrValue(author.Get()) != L"QiQiIME") {
        throw std::runtime_error("Scheduled task author does not match QiQiIME");
    }
    qiqi::ScopedBstr description;
    RequireTaskAcceptance(
        registration_info->get_Description(
            description.Put()),
        "Task description");
    const wchar_t* const expected_description =
        qiqi::DetectSystemPreferredUiLanguage() ==
                qiqi::UiLanguage::ZhCn
            ? L"用户登录后启动 QiQiIME Broker Launcher，并在它停止后重新启动。"
            : L"Starts the QiQiIME Broker Launcher after user logon "
              L"and starts it again if it stops.";
    if (TaskBstrValue(description.Get()) !=
        expected_description) {
        throw std::runtime_error(
            "Scheduled task description "
            "does not match the user UI language");
    }

    Microsoft::WRL::ComPtr<
        IPrincipal>
        principal;
    RequireTaskAcceptance(
        definition->get_Principal(
            principal
                .GetAddressOf()),
        "Task principal");
    TASK_LOGON_TYPE logon =
        TASK_LOGON_NONE;
    TASK_RUNLEVEL_TYPE run_level =
        TASK_RUNLEVEL_HIGHEST;
    qiqi::ScopedBstr principal_sid;
    RequireTaskAcceptance(
        principal->get_LogonType(
            &logon),
        "Task logon type");
    RequireTaskAcceptance(
        principal->get_RunLevel(
            &run_level),
        "Task run level");
    RequireTaskAcceptance(
        principal->get_UserId(
            principal_sid
                .Put()),
        "Task principal user");
    if (logon !=
            TASK_LOGON_INTERACTIVE_TOKEN ||
        run_level !=
            TASK_RUNLEVEL_LUA ||
        !TaskUserMatchesSid(
            TaskBstrValue(
                principal_sid.Get()),
            expected_user_sid)) {
        throw std::runtime_error(
            "Scheduled task principal "
            "does not use the current "
            "unelevated user");
    }

    Microsoft::WRL::ComPtr<
        ITriggerCollection>
        triggers;
    RequireTaskAcceptance(
        definition->get_Triggers(
            triggers
                .GetAddressOf()),
        "Task triggers");
    long trigger_count = 0;
    RequireTaskAcceptance(
        triggers->get_Count(
            &trigger_count),
        "Task trigger count");
    if (trigger_count != 2) {
        throw std::runtime_error(
            "Scheduled task must have logon and recovery triggers");
    }
    Microsoft::WRL::ComPtr<
        ITrigger>
        trigger;
    RequireTaskAcceptance(
        triggers->get_Item(
            1,
            trigger.GetAddressOf()),
        "Task trigger item");
    TASK_TRIGGER_TYPE2 trigger_type =
        TASK_TRIGGER_REGISTRATION;
    enabled = VARIANT_FALSE;
    RequireTaskAcceptance(
        trigger->get_Type(
            &trigger_type),
        "Task trigger type");
    RequireTaskAcceptance(
        trigger->get_Enabled(
            &enabled),
        "Task trigger enabled");
    if (trigger_type !=
            TASK_TRIGGER_LOGON ||
        enabled !=
            VARIANT_TRUE) {
        throw std::runtime_error(
            "Scheduled task is not "
            "an enabled logon trigger");
    }
    Microsoft::WRL::ComPtr<
        ILogonTrigger>
        logon_trigger;
    RequireTaskAcceptance(
        trigger.As(
            &logon_trigger),
        "Task logon trigger");
    qiqi::ScopedBstr trigger_sid;
    RequireTaskAcceptance(
        logon_trigger->get_UserId(
            trigger_sid.Put()),
        "Task trigger user");
    if (!TaskUserMatchesSid(
            TaskBstrValue(
                trigger_sid.Get()),
            expected_user_sid)) {
        throw std::runtime_error(
            "Scheduled task trigger "
            "targets another user");
    }

    Microsoft::WRL::ComPtr<ITrigger> recovery;
    RequireTaskAcceptance(triggers->get_Item(2, recovery.GetAddressOf()), "Task recovery trigger");
    TASK_TRIGGER_TYPE2 recovery_type = TASK_TRIGGER_LOGON;
    VARIANT_BOOL recovery_enabled = VARIANT_FALSE;
    qiqi::ScopedBstr start_boundary;
    qiqi::ScopedBstr end_boundary;
    RequireTaskAcceptance(recovery->get_Type(&recovery_type), "Recovery trigger type");
    RequireTaskAcceptance(recovery->get_Enabled(&recovery_enabled), "Recovery trigger enabled");
    RequireTaskAcceptance(recovery->get_StartBoundary(start_boundary.Put()), "Recovery start boundary");
    RequireTaskAcceptance(recovery->get_EndBoundary(end_boundary.Put()), "Recovery end boundary");
    Microsoft::WRL::ComPtr<IRepetitionPattern> repeat;
    RequireTaskAcceptance(recovery->get_Repetition(repeat.GetAddressOf()), "Recovery repetition");
    qiqi::ScopedBstr interval;
    qiqi::ScopedBstr duration;
    VARIANT_BOOL stop_at_duration_end = VARIANT_TRUE;
    RequireTaskAcceptance(repeat->get_Interval(interval.Put()), "Recovery repetition interval");
    RequireTaskAcceptance(repeat->get_Duration(duration.Put()), "Recovery repetition duration");
    RequireTaskAcceptance(repeat->get_StopAtDurationEnd(&stop_at_duration_end), "Recovery stop policy");
    DATE next_run = 0;
    RequireTaskAcceptance(registered->get_NextRunTime(&next_run), "Recovery next run");
    if (recovery_type != TASK_TRIGGER_TIME || recovery_enabled != VARIANT_TRUE ||
        TaskBstrValue(start_boundary.Get()).empty() || !TaskBstrValue(end_boundary.Get()).empty() ||
        TaskBstrValue(interval.Get()) != L"PT1M" || !TaskBstrValue(duration.Get()).empty() ||
        stop_at_duration_end != VARIANT_FALSE || next_run == 0) {
        throw std::runtime_error("Scheduled task must repeat every minute without expiring");
    }

    Microsoft::WRL::ComPtr<
        ITaskSettings>
        settings;
    RequireTaskAcceptance(
        definition->get_Settings(
            settings
                .GetAddressOf()),
        "Task settings");
    TASK_INSTANCES_POLICY instances =
        TASK_INSTANCES_PARALLEL;
    VARIANT_BOOL battery_start =
        VARIANT_TRUE;
    VARIANT_BOOL battery_stop =
        VARIANT_TRUE;
    VARIANT_BOOL start_available =
        VARIANT_FALSE;
    VARIANT_BOOL network_only =
        VARIANT_TRUE;
    qiqi::ScopedBstr execution_limit;
    RequireTaskAcceptance(
        settings
            ->get_MultipleInstances(
                &instances),
        "Task multiple instances");
    RequireTaskAcceptance(
        settings
            ->get_DisallowStartIfOnBatteries(
                &battery_start),
        "Task battery start");
    RequireTaskAcceptance(
        settings
            ->get_StopIfGoingOnBatteries(
                &battery_stop),
        "Task battery stop");
    RequireTaskAcceptance(
        settings
            ->get_StartWhenAvailable(
                &start_available),
        "Task start when available");
    RequireTaskAcceptance(
        settings
            ->get_RunOnlyIfNetworkAvailable(
                &network_only),
        "Task network availability");
    RequireTaskAcceptance(
        settings
            ->get_ExecutionTimeLimit(
                execution_limit
                    .Put()),
        "Task execution limit");
    if (instances !=
            TASK_INSTANCES_IGNORE_NEW ||
        battery_start !=
            VARIANT_FALSE ||
        battery_stop !=
            VARIANT_FALSE ||
        start_available !=
            VARIANT_TRUE ||
        network_only !=
            VARIANT_FALSE ||
        TaskBstrValue(
            execution_limit.Get()) !=
            L"PT0S") {
        throw std::runtime_error(
            "Scheduled task restart "
            "or runtime policy mismatch");
    }

    Microsoft::WRL::ComPtr<
        IActionCollection>
        actions;
    RequireTaskAcceptance(
        definition->get_Actions(
            actions
                .GetAddressOf()),
        "Task actions");
    long action_count = 0;
    RequireTaskAcceptance(
        actions->get_Count(
            &action_count),
        "Task action count");
    if (action_count != 1) {
        throw std::runtime_error(
            "Scheduled task action "
            "count mismatch");
    }
    Microsoft::WRL::ComPtr<
        IAction>
        action;
    RequireTaskAcceptance(
        actions->get_Item(
            1,
            action.GetAddressOf()),
        "Task action item");
    TASK_ACTION_TYPE action_type =
        TASK_ACTION_COM_HANDLER;
    RequireTaskAcceptance(
        action->get_Type(
            &action_type),
        "Task action type");
    if (action_type !=
        TASK_ACTION_EXEC) {
        throw std::runtime_error(
            "Scheduled task action "
            "is not executable");
    }
    Microsoft::WRL::ComPtr<
        IExecAction>
        exec_action;
    RequireTaskAcceptance(
        action.As(
            &exec_action),
        "Task exec action");
    qiqi::ScopedBstr action_path;
    qiqi::ScopedBstr working_directory;
    RequireTaskAcceptance(
        exec_action->get_Path(
            action_path.Put()),
        "Task action path");
    RequireTaskAcceptance(
        exec_action
            ->get_WorkingDirectory(
                working_directory
                    .Put()),
        "Task working directory");
    if (TaskBstrValue(
            action_path.Get()) !=
            executable.native() ||
        TaskBstrValue(
            working_directory
                .Get()) !=
            executable
                .parent_path()
                .native()) {
        throw std::runtime_error(
            "Scheduled task action "
            "path mismatch");
    }
}

int RunLauncherTaskAcceptance() {
    qiqi::ScopedKernelHandle token;
    if (!::OpenProcessToken(
            ::GetCurrentProcess(),
            TOKEN_QUERY,
            token.Put())) {
        ThrowTaskAcceptance(
            "Open process token",
            qiqi::
                LastErrorToHResult());
    }
    DWORD session_id = 0;
    if (!::ProcessIdToSessionId(
            ::GetCurrentProcessId(),
            &session_id)) {
        ThrowTaskAcceptance(
            "Query process session",
            qiqi::
                LastErrorToHResult());
    }
    const HRESULT eligible =
        qiqi::config::
            RequireUnelevatedDesktopToken(
                token.Get(),
                SECURITY_MANDATORY_MEDIUM_RID);
    if (session_id == 0 ||
        eligible ==
            E_ACCESSDENIED) {
        std::cout
            << "SKIP: Task Scheduler "
               "acceptance requires an "
               "unelevated desktop session.\n";
        return 77;
    }
    RequireTaskAcceptance(
        eligible,
        "Task test token");

    const auto launcher =
        qiqi::GetModuleFilePath(
            nullptr)
                .parent_path() /
        qiqi::config::
            kBrokerLauncherExecutable;
    if (!std::filesystem::
            is_regular_file(
                launcher)) {
        throw std::runtime_error(
            "Broker Launcher test "
            "executable is missing");
    }
    const std::wstring task_name =
        L"QiQiIMEBrokerLauncher-Acceptance-" +
        std::to_wstring(
            ::GetCurrentProcessId());
    alignas(TOKEN_USER)
        std::array<
            BYTE,
            sizeof(TOKEN_USER) +
                SECURITY_MAX_SID_SIZE>
        storage{};
    DWORD token_size = 0;
    if (!::GetTokenInformation(
            token.Get(),
            TokenUser,
            storage.data(),
            gsl::narrow_cast<DWORD>(
                storage.size()),
            &token_size)) {
        ThrowTaskAcceptance(
            "Read task test SID",
            qiqi::
                LastErrorToHResult());
    }
    const auto* const token_user =
        reinterpret_cast<
            const TOKEN_USER*>(
            storage.data());
    bool clean = false;
    const auto remove_task =
        gsl::finally(
            [&]() noexcept {
                if (clean) return;
                const HRESULT removed =
                    qiqi::config::
                        RemoveBrokerLauncherTask(
                            task_name);
                QIQI_TEST_CHECK_CLEANUP(
                    SUCCEEDED(removed));
            });
    RequireTaskAcceptance(
        qiqi::config::
            RemoveBrokerLauncherTask(
                task_name),
        "Remove stale task");
    RequireTaskAcceptance(
        qiqi::config::
            SyncBrokerLauncherTask(
                true,
                launcher,
                task_name),
        "Register task");

    const qiqi::
        ScopedComInitialization com(
            COINIT_MULTITHREADED,
            qiqi::
                ComChangedApartmentMode::
                    ReuseExisting);
    RequireTaskAcceptance(
        com.Result(),
        "Task acceptance COM");
    Microsoft::WRL::ComPtr<
        ITaskService>
        service;
    RequireTaskAcceptance(
        ::CoCreateInstance(
            __uuidof(TaskScheduler),
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(
                service
                    .GetAddressOf())),
        "Task scheduler COM");
    VARIANT empty;
    ::VariantInit(&empty);
    RequireTaskAcceptance(
        service->Connect(
            empty,
            empty,
            empty,
            empty),
        "Task scheduler connect");
    qiqi::ScopedBstr root_name(
        ::SysAllocString(
            L"\\"));
    if (!root_name) {
        throw std::runtime_error(
            "Could not allocate task "
            "root path");
    }
    qiqi::ScopedBstr task_bstr(
        ::SysAllocStringLen(
            task_name.data(),
            gsl::narrow_cast<UINT>(
                task_name.size())));
    if (!task_bstr) {
        throw std::runtime_error(
            "Could not allocate task "
            "name");
    }
    Microsoft::WRL::ComPtr<
        ITaskFolder>
        root;
    RequireTaskAcceptance(
        service->GetFolder(
            root_name.Get(),
            root.GetAddressOf()),
        "Task scheduler root");
    Microsoft::WRL::ComPtr<
        IRegisteredTask>
        registered;
    RequireTaskAcceptance(
        root->GetTask(
            task_bstr.Get(),
            registered
                .GetAddressOf()),
        "Read registered task");
    VerifyLauncherScheduledTask(
        registered.Get(),
        launcher,
        token_user
            ->User.Sid);

    RequireTaskAcceptance(
        qiqi::config::
            SyncBrokerLauncherTask(
                false,
                {},
                task_name),
        "Disable task");
    qiqi::ResetComPtrNoThrow(
        registered);
    RequireTaskAcceptance(
        root->GetTask(
            task_bstr.Get(),
            registered
                .GetAddressOf()),
        "Read disabled task");
    VARIANT_BOOL enabled =
        VARIANT_TRUE;
    RequireTaskAcceptance(
        registered->get_Enabled(
            &enabled),
        "Read disabled state");
    if (enabled !=
        VARIANT_FALSE) {
        throw std::runtime_error(
            "Launcher task remained "
            "enabled");
    }

    RequireTaskAcceptance(
        qiqi::config::
            SyncBrokerLauncherTask(
                true,
                launcher,
                task_name),
        "Re-enable task");
    qiqi::ResetComPtrNoThrow(
        registered);
    RequireTaskAcceptance(
        root->GetTask(
            task_bstr.Get(),
            registered
                .GetAddressOf()),
        "Read re-enabled task");
    VerifyLauncherScheduledTask(
        registered.Get(),
        launcher,
        token_user
            ->User.Sid);

    RequireTaskAcceptance(
        qiqi::config::
            RemoveBrokerLauncherTask(
                task_name),
        "Remove task");
    qiqi::ResetComPtrNoThrow(
        registered);
    const HRESULT missing =
        root->GetTask(
            task_bstr.Get(),
            registered
                .GetAddressOf());
    if (SUCCEEDED(missing)) {
        throw std::runtime_error(
            "Launcher task survived "
            "removal");
    }
    clean = true;
    RequireTaskAcceptance(
        qiqi::config::
            RemoveBrokerLauncherTask(
                task_name),
        "Remove missing task");
    std::cout
        << "[PASS] Launcher task is "
           "user-scoped and unelevated, with logon startup "
           "and one-minute recovery triggers.\n";
    return 0;
}

void CheckDataStore() {
    {
        const qiqi::test::ScopedTestLocalAppData invalid(L"relative");
        qiqi::broker::DataStore store;
        qiqi::config::Snapshot snapshot;
        qiqi::data::Request request;
        request.mutations = {{.kind = qiqi::data::Kind::UserDictionary,
            .operation = qiqi::data::Operation::Add, .packed_code = qiqi::PackWubiCode(L"abcd"), .word = L"test"}};
        request.user_dictionary_selection.emplace();
        qiqi::data::Result result;
        std::optional<std::filesystem::path> user_directory, primary_directory;
        QIQI_TEST_CHECK(store.Apply(snapshot, request, result, user_directory, primary_directory) ==
            HRESULT_FROM_WIN32(ERROR_DIRECTORY));
        QIQI_TEST_CHECK(!user_directory && !primary_directory);
    }
    const auto root =
        std::filesystem::
            temp_directory_path() /
        (L"qiqiime_data_broker_" +
         std::to_wstring(
             ::GetCurrentProcessId()));
    std::error_code error;
    std::filesystem::remove_all(
        root, error);
    QIQI_TEST_CHECK(!error);
    QIQI_TEST_CHECK(
        std::filesystem::
            create_directories(
                root));
    const auto cleanup =
        gsl::finally(
            [&]() noexcept {
                std::error_code remove_error;
                std::filesystem::
                    remove_all(
                        root,
                        remove_error);
                QIQI_TEST_CHECK(
                    !remove_error);
            });
    const auto user_path =
        root / L"user_dict.txt";
    const auto phrase_path =
        root /
        L"phrase_freq.qfreq";
    qiqi::config::Snapshot snapshot;
    snapshot.value.user_dict_path =
        user_path.wstring();
    qiqi::broker::DataStore store(
        phrase_path);

    const auto apply =
        [&](const qiqi::data::Mutation&
                mutation,
            qiqi::data::Result& result,
            std::optional<
                std::filesystem::path>&
                user_directory,
            std::optional<
                std::filesystem::path>&
                primary_directory) {
            qiqi::data::Request
                request;
            request.mutations = {
                mutation,
            };
            if (mutation.kind == qiqi::data::Kind::UserDictionary) {
                request.user_dictionary_selection = snapshot.value.user_dict_path;
            }
            return store.Apply(
                snapshot,
                request,
                result,
                user_directory,
                primary_directory);
        };

    qiqi::data::Result data_result;
    std::optional<
        std::filesystem::path>
        user_directory;
    std::optional<
        std::filesystem::path>
        primary_directory;
    QIQI_TEST_CHECK(
        apply(
            {
                .kind =
                    qiqi::data::Kind::
                        UserDictionary,
                .operation =
                    qiqi::data::
                        Operation::Add,
                .packed_code =
                    qiqi::PackWubiCode(
                        L"abcd"),
                .word = L"用户词",
            },
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);
    QIQI_TEST_CHECK(
        user_directory ==
        qiqi::
            GetSyncChannelDirectoryForFile(
                user_path) &&
        !primary_directory &&
        std::filesystem::exists(
            user_path));

    qiqi::data::Request user_replace;
    user_replace.user_dictionary_selection = snapshot.value.user_dict_path;
    user_replace.mutations = {
        {
            .kind =
                qiqi::data::Kind::
                    UserDictionary,
            .operation =
                qiqi::data::Operation::
                    Restore,
            .entries = {
                {qiqi::PackWubiCode(
                     L"efgh"),
                 {L"替换用户词"}},
            },
            .replace_existing =
                true,
        },
    };
    const auto next_user_path = root / L"other-dictionary.txt";
    snapshot.value.user_dict_path = next_user_path.wstring();
    QIQI_TEST_CHECK(store.Apply(snapshot, user_replace, data_result, user_directory, primary_directory) ==
        qiqi::data::kUserDictionarySelectionChanged);
    QIQI_TEST_CHECK(!user_directory && !primary_directory && !std::filesystem::exists(next_user_path));
    snapshot.value.user_dict_path = user_path.wstring();
    QIQI_TEST_CHECK(
        store.Apply(
            snapshot,
            user_replace,
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);
    qiqi::dict_import::WordMap
        replaced_user;
    qiqi::dict_import::State
        replaced_imports;
    QIQI_TEST_CHECK(
        qiqi::dictdetail::
            ReadUserDictionaryDocumentResult(
                user_path,
                replaced_user,
                replaced_imports) ==
        S_OK);
    QIQI_TEST_CHECK(
        replaced_user ==
        user_replace.mutations
            .front()
            .entries);
    const qiqi::data::Mutation
        remove_replaced{
            .kind =
                qiqi::data::Kind::
                    UserDictionary,
            .operation =
                qiqi::data::Operation::
                    Remove,
            .packed_code =
                qiqi::PackWubiCode(
                    L"efgh"),
            .word = L"替换用户词",
        };
    QIQI_TEST_CHECK(
        apply(
            remove_replaced,
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);
    QIQI_TEST_CHECK(
        apply(
            remove_replaced,
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);

    qiqi::data::Request phrase_request;
    phrase_request.mutations = {
        {
            .kind =
                qiqi::data::Kind::
                    PhraseFrequency,
            .operation =
                qiqi::data::Operation::
                    Reorder,
            .packed_code =
                qiqi::PackWubiCode(
                    L"abcd"),
            .word = L"词频一",
        },
        {
            .kind =
                qiqi::data::Kind::
                    PhraseFrequency,
            .operation =
                qiqi::data::Operation::
                    Reorder,
            .packed_code =
                qiqi::PackWubiCode(
                    L"abcd"),
            .word = L"词频二",
        },
    };
    QIQI_TEST_CHECK(
        store.Apply(
            snapshot,
            phrase_request,
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);
    QIQI_TEST_CHECK(
        !user_directory &&
        !primary_directory &&
        std::filesystem::exists(
            phrase_path) &&
        data_result
                .phrase_frequency_baseline !=
            GUID_NULL &&
        data_result
                .phrase_frequency_sequence >
            0);
    qiqi::DictionaryRuntime reader;
    QIQI_TEST_CHECK(
        reader.LoadPhraseFrequencies(
            phrase_path));
    QIQI_TEST_CHECK(
        reader.PromotedPhrases()
                .at(qiqi::PackWubiCode(
                    L"abcd")) ==
        (std::vector<std::wstring>{
            L"词频二",
            L"词频一",
        }));

    qiqi::data::Request
        phrase_restore;
    phrase_restore.mutations = {
        {
            .kind =
                qiqi::data::Kind::
                    PhraseFrequency,
            .operation =
                qiqi::data::Operation::
                    Restore,
            .entries = {
                {qiqi::PackWubiCode(
                     L"wxyz"),
                 {L"恢复词频甲",
                  L"恢复词频乙"}},
            },
            .replace_existing =
                true,
        },
    };
    QIQI_TEST_CHECK(
        store.Apply(
            snapshot,
            phrase_restore,
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);
    qiqi::DictionaryRuntime
        restored_phrase_reader;
    QIQI_TEST_CHECK(
        restored_phrase_reader
            .LoadPhraseFrequencies(
                phrase_path));
    QIQI_TEST_CHECK(
        restored_phrase_reader
                .PromotedPhrases() ==
        phrase_restore.mutations
            .front()
            .entries);

    const std::string_view
        primary_text =
        "# restored primary\n"
        "aaaa 恢复主词\n";
    qiqi::data::Request
        primary_restore;
    primary_restore.mutations = {
        {
            .kind =
                qiqi::data::Kind::
                    PrimaryDictionary,
            .operation =
                qiqi::data::Operation::
                    Restore,
            .bytes =
                std::vector<uint8_t>(
                    primary_text.begin(),
                    primary_text.end()),
        },
    };
    QIQI_TEST_CHECK(
        store.Apply(
            snapshot,
            primary_restore,
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);
    const auto restored_primary =
        qiqi::
            GetManagedRestoredPrimaryPath(
                user_path,
                false);
    QIQI_TEST_CHECK(
        data_result
                .primary_dictionary_path ==
            restored_primary.wstring() &&
        std::filesystem::exists(
            restored_primary));

    qiqi::dict_import::WordMap
        imported{
            {qiqi::PackWubiCode(
                 L"efgh"),
             {L"导入甲",
              L"导入乙"}},
        };
    QIQI_TEST_CHECK(
        apply(
            {
                .kind =
                    qiqi::data::Kind::
                        UserDictionary,
                .operation =
                    qiqi::data::Operation::
                        Import,
                .word = L"来源词库.txt",
                .entries =
                    imported,
            },
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);
    QIQI_TEST_CHECK(
        data_result.import_summary
                .added ==
            2 &&
        data_result.import_summary
                .associated ==
            2);
    reader.SetUserDictPath(
        user_path);
    qiqi::dict_import::State imports;
    QIQI_TEST_CHECK(
        reader.ReadImportSourcesResult(
            imports) ==
        S_OK &&
        imports.present &&
        imports.sources.size() ==
            1);
    const auto source_id =
        imports.sources.front()
            .id;
    QIQI_TEST_CHECK(
        apply(
            {
                .kind =
                    qiqi::data::Kind::
                        UserDictionary,
                .operation =
                    qiqi::data::
                        Operation::
                            RenameImportSource,
                .word = source_id,
                .replacement_word =
                    L"导入来源",
            },
            data_result,
            user_directory,
            primary_directory) ==
        S_OK);
    QIQI_TEST_CHECK(
        reader.ReadImportSourcesResult(
            imports) ==
            S_OK &&
        imports.sources.front()
                .name ==
            L"导入来源");
    qiqi::dict_import::RemovalPlan source_removal;
    QIQI_TEST_CHECK(reader.PreviewImportSourceRemovalResult(source_id, source_removal) == S_OK &&
        source_removal.removable.size() == 2);
    QIQI_TEST_CHECK(apply(
        {.kind = qiqi::data::Kind::UserDictionary,
         .operation = qiqi::data::Operation::RemoveImportSourceEntries,
         .word = source_id,
         .metadata = std::string(64, '0')},
        data_result, user_directory, primary_directory) ==
        HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH));
    QIQI_TEST_CHECK(apply(
        {.kind = qiqi::data::Kind::UserDictionary,
         .operation = qiqi::data::Operation::RemoveImportSourceEntries,
         .word = source_id,
         .metadata = source_removal.revision},
        data_result, user_directory, primary_directory) == S_OK);
    QIQI_TEST_CHECK(reader.ReadImportSourcesResult(imports) == S_OK && imports.sources.empty());
    qiqi::DictionaryRuntime after_source_removal;
    after_source_removal.SetUserDictPath(user_path);
    QIQI_TEST_CHECK(after_source_removal.SynchronizeUserDictionary(qiqi::sync::InputBoundary::NewInput) == S_OK &&
        !after_source_removal.UserDictionaryEntries().contains(qiqi::PackWubiCode(L"efgh")));

    qiqi::data::Request invalid;
    invalid.mutations = {
        {
            .kind =
                qiqi::data::Kind::
                    PhraseFrequency,
            .operation =
                qiqi::data::Operation::
                    Reorder,
            .packed_code =
                qiqi::PackWubiCode(
                    L"abcd"),
            .word = L"不应写入",
        },
        {
            .kind =
                qiqi::data::Kind::
                    UserDictionary,
            .operation =
                qiqi::data::Operation::
                    Add,
            .packed_code =
                qiqi::PackWubiCode(
                    L"wxyz"),
            .word = L"不应写入",
        },
    };
    QIQI_TEST_CHECK(
        FAILED(
            store.Apply(
                snapshot,
                invalid,
                data_result,
                user_directory,
                primary_directory)));
    qiqi::DictionaryRuntime final_reader;
    final_reader.SetUserDictPath(
        user_path);
    QIQI_TEST_CHECK(
        SUCCEEDED(
            final_reader
                .SynchronizeUserDictionary(
                    qiqi::sync::
                        InputBoundary::
                            NewInput)));
    QIQI_TEST_CHECK(
        !final_reader
             .UserDictionaryEntries()
             .contains(
                 qiqi::PackWubiCode(
                     L"wxyz")));
}

void CheckDictionaryWriteReceipt(const std::wstring& subkey) {
    const qiqi::test::ConfigTestEnvironment environment;
    const auto user = environment.AppDataDirectory() / L"broker-user.txt";
    qiqi::broker::Runtime writer(subkey);
    qiqi::broker::ConfigStore store(subkey);
    QIQI_TEST_CHECK(writer.InitializeConfiguration() == S_OK);
    qiqi::config::Snapshot initial;
    QIQI_TEST_CHECK(store.Read(initial) == S_OK);
    initial.value.user_dict_path = user.wstring();
    qiqi::config::Snapshot configured;
    QIQI_TEST_CHECK(store.Save(initial.revision, initial.value, configured) == S_OK);

    static std::atomic<unsigned int> notification_calls{0};
    notification_calls.store(0, std::memory_order_relaxed);
    const auto previous_notification = qiqi::SetStandaloneCompartmentIncrementOverrideForTest(
        [](REFGUID compartment) noexcept {
            if (compartment != qiqi::kGuidCompartmentConfigVersion) return E_UNEXPECTED;
            notification_calls.fetch_add(1, std::memory_order_relaxed);
            return E_ACCESSDENIED;
        });
    const auto reset_notification = gsl::finally([previous_notification]() noexcept {
        qiqi::SetStandaloneCompartmentIncrementOverrideForTest(previous_notification);
    });
    const auto request_trace = trace::CreateContext();
    const GUID activity = trace::CreateContext().caller_activity_id;
    trace::Result receipt{.broker_activity_id = activity};
    qiqi::data::Result result;
    qiqi::data::Request request{.mutations = {{.kind = qiqi::data::Kind::UserDictionary,
        .operation = qiqi::data::Operation::Add, .packed_code = qiqi::PackWubiCode(L"abcd"),
        .word = L"fixture"}}};
    QIQI_TEST_CHECK(writer.ApplyDataMutations(request, request_trace, result, receipt) ==
        qiqi::data::kUserDictionarySelectionChanged);
    QIQI_TEST_CHECK(!std::filesystem::exists(user) && notification_calls.load(std::memory_order_relaxed) == 0);
    request.user_dictionary_selection = configured.value.user_dict_path;
    request.expected_config_revision = initial.revision;
    QIQI_TEST_CHECK(writer.ApplyDataMutations(request, request_trace, result, receipt) ==
        HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH));
    QIQI_TEST_CHECK(!std::filesystem::exists(user));
    request.expected_config_revision = configured.revision;
    QIQI_TEST_CHECK(writer.ApplyDataMutations(request, request_trace, result, receipt) == S_OK);

    qiqi::config::Snapshot published;
    QIQI_TEST_CHECK(store.Read(published) == S_OK);
    QIQI_TEST_CHECK(published.revision > configured.revision &&
        published.user_dict_sync_directory == qiqi::GetSyncChannelDirectoryForFile(user));
    QIQI_TEST_CHECK(receipt.revision == published.revision && receipt.commit_revision == published.revision &&
        receipt.commit_trace_id == request_trace.trace_id && receipt.commit_activity_id == activity);
    QIQI_TEST_CHECK(notification_calls.load(std::memory_order_relaxed) == 1);
    qiqi::dict_import::WordMap entries;
    qiqi::dict_import::State imports;
    QIQI_TEST_CHECK(qiqi::dictdetail::ReadUserDictionaryDocumentResult(user, entries, imports) == S_OK);
    QIQI_TEST_CHECK(entries.at(qiqi::PackWubiCode(L"abcd")) == std::vector<std::wstring>{L"fixture"});
}

} // namespace

namespace qiqi::test {

void CheckWriteRelayAdmission(const std::wstring& subkey, std::span<const byte> isolated, std::span<const byte> installed) {
    const ScopedComInitialization com(COINIT_MULTITHREADED);
    QIQI_TEST_CHECK(SUCCEEDED(com.Result()));
    broker::Runtime desktop(subkey);
    broker::Runtime read_only(L"Software\\QiQiIME_BrokerWithoutRelay", config::BrokerEndpoint::Reader);
    broker::Runtime relay_reader(subkey, config::BrokerEndpoint::Reader);
    broker::Runtime installed_reader(L"", config::BrokerEndpoint::Reader);
    Microsoft::WRL::ComPtr<IQiQiWriteRelay> relay;
    for (const auto runtime : {std::ref(desktop), std::ref(read_only)}) {
        const auto factory = broker::CreateConfigBrokerFactory(runtime.get());
        QIQI_TEST_CHECK(factory && factory->CreateInstance(nullptr, IID_PPV_ARGS(relay.GetAddressOf())) == E_NOINTERFACE);
        QIQI_TEST_CHECK(!relay);
    }
    constexpr std::array<byte, 1> truncated{};
    const auto check = [&](HANDLE token, HRESULT revert, std::span<const byte> frame, HRESULT expected) {
        WithTestCaller(revert, token, [&] {
            ULONG size = gsl::narrow_cast<ULONG>(frame.size());
            byte* data = nullptr;
            const HRESULT result = relay->Submit(gsl::narrow_cast<ULONG>(frame.size()), frame.data(), &size, &data);
            const ScopedCoTaskMem free(data);
            if (result != expected) {
                std::cerr << "Write relay admission: expected 0x" << std::hex << expected << ", got 0x" << result << '\n';
            }
            QIQI_TEST_CHECK(result == expected && size == 0 && !data);
        });
    };
    const auto zero = CaptureLpacTestToken();
    QIQI_TEST_CHECK(zero);
    const auto registry = CaptureLpacTestToken(L"registryRead");
    QIQI_TEST_CHECK(registry);
    const auto lpac = CaptureLpacTestToken(L"lpacCom");
    QIQI_TEST_CHECK(lpac);
    const std::vector<byte> oversized(broker::cfgproto::kMaxFrameBytes + 1);

    namespace wire = broker::cfgproto;
    for (const auto runtime : {std::ref(relay_reader), std::ref(installed_reader)}) {
        const bool installed_store = runtime.get().UsesInstalledStore();
        const auto expected = installed_store ? installed : isolated;
        const auto wrong_domain = installed_store ? isolated : installed;
        const auto domain = installed_store ? wire::FrameDomain::Installed : wire::FrameDomain::Isolated;
        wire::Frame request;
        QIQI_TEST_CHECK(wire::DecodeFrame(expected, wire::FrameKind::Request, request, domain) == S_OK);
        const auto factory = broker::CreateConfigBrokerFactory(runtime.get());
        QIQI_TEST_CHECK(factory && factory->CreateInstance(nullptr, IID_PPV_ARGS(relay.GetAddressOf())) == S_OK && relay);
        check(nullptr, S_OK, truncated, E_ACCESSDENIED);
        check(zero.Get(), S_OK, truncated, E_ACCESSDENIED);
        check(registry.Get(), S_OK, truncated, E_ACCESSDENIED);
        check(lpac.Get(), S_OK, truncated, HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
        check(lpac.Get(), E_UNEXPECTED, truncated, E_UNEXPECTED);
        check(lpac.Get(), S_OK, {}, E_POINTER);
        check(lpac.Get(), S_OK, oversized, HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW));
        check(lpac.Get(), S_OK, wrong_domain, HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
        WithTestCaller(S_OK, lpac.Get(), [&] {
            ULONG size = 0;
            byte* raw = nullptr;
            const HRESULT result = relay->Submit(gsl::narrow_cast<ULONG>(expected.size()), expected.data(), &size, &raw);
            const ScopedCoTaskMem free(raw);
            QIQI_TEST_CHECK(result == S_OK && raw && size <= wire::kMaxReceiptBytes);
            wire::Frame receipt;
            QIQI_TEST_CHECK(wire::DecodeFrame(std::span(raw, size), wire::FrameKind::Receipt, receipt, domain) == S_OK);
            QIQI_TEST_CHECK(receipt.id == request.id && receipt.operation == request.operation);
            codec::BinarySpanReader body(receipt.payload);
            QIQI_TEST_CHECK(std::bit_cast<HRESULT>(body.ReadLe32()) == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED) &&
                body.Valid() && body.Empty());
        });
        ResetComPtrNoThrow(relay);
    }
    std::cout << "[PASS] Only lpacCom reached frame validation on installed and isolated Low Readers; desktop and other stores hide the relay.\n";
    std::cout << "[PASS] Submit checked frame domain and bounds before wake and returned a correlated rejection for an unknown operation.\n";
}

HRESULT SubmitWriteProbe(std::wstring_view subkey, HANDLE token, std::span<const byte> frame,
    ULONG& size, byte*& data) {
    const ScopedComInitialization com(COINIT_MULTITHREADED);
    QIQI_TEST_CHECK(SUCCEEDED(com.Result()));
    broker::Runtime reader(std::wstring(subkey), config::BrokerEndpoint::Reader);
    QIQI_TEST_CHECK(reader.IntegrityRid() == SECURITY_MANDATORY_LOW_RID);
    const auto factory = broker::CreateConfigBrokerFactory(reader);
    Microsoft::WRL::ComPtr<IQiQiWriteRelay> relay;
    QIQI_TEST_CHECK(factory && factory->CreateInstance(nullptr, IID_PPV_ARGS(relay.GetAddressOf())) == S_OK);
    HRESULT result = E_PENDING;
    WithTestCaller(S_OK, token, [&] {
        result = relay->Submit(gsl::narrow_cast<ULONG>(frame.size()), frame.data(), &size, &data);
    });
    return result;
}

} // namespace qiqi::test

int wmain(int argc, wchar_t** argv) {
    if (argc > 1) {
        QIQI_TEST_CHECK(argv);
        const std::span<wchar_t* const> args(argv, gsl::narrow_cast<size_t>(argc));
        if (args.size() == 2 &&
            std::wstring_view(
                gsl::at(
                    args,
                    1)) ==
                L"--launcher-task-acceptance") {
            try {
                return RunLauncherTaskAcceptance();
            } catch (
                const std::exception&
                    error) {
                std::cerr
                    << "Launcher task "
                       "acceptance failed: "
                    << error.what()
                    << '\n';
                return 1;
            } catch (...) {
                std::cerr
                    << "Launcher task "
                       "acceptance failed "
                       "with an unknown "
                       "exception.\n";
                return 1;
            }
        }
        return qiqi::test::RunWriteProbe(args.subspan<1>());
    }
    CheckCallerSecurityPolicy();
    CheckBrokerHandoffPolicy();
    CheckDataStore();
    const std::wstring subkey =
        L"Software\\QiQiIME_BrokerStore_" +
        std::to_wstring(
            ::GetCurrentProcessId());
    const std::wstring opt_in_subkey = subkey + L"_OptIn";
    const std::wstring receipt_subkey = subkey + L"_Receipt";
    CheckBrokerWriteWakeStartupGrace(
        subkey);
    CheckBrokerHandoffReleasesMutex(subkey);
    const auto cleanup =
        gsl::finally(
            [&]() noexcept {
                for (const auto* path : {subkey.c_str(), opt_in_subkey.c_str(), receipt_subkey.c_str()}) {
                    const LSTATUS status = ::RegDeleteTreeW(HKEY_CURRENT_USER, path);
                    QIQI_TEST_CHECK(status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND);
                }
            });

    CheckDictionaryWriteReceipt(receipt_subkey);
    CheckLauncherTaskRequests();
    CheckLauncherTaskLookupPolicy();
    CheckLauncherTaskSuspension();
    CheckLegacyLauncherRunMigration(
        opt_in_subkey);
    CheckConfigStoreLauncherLifecycle(
        opt_in_subkey);
    CheckCallerReversion(subkey);
    qiqi::broker::Runtime reader(subkey, qiqi::config::BrokerEndpoint::Reader);
    QIQI_TEST_CHECK(reader.InitializeConfiguration() == S_OK);
    qiqi::broker::ConfigStore store(
        subkey);
    qiqi::config::Snapshot first;
    first.revision = 1234;
    first.value.page_size = 7;
    const qiqi::config::Snapshot uninitialized_output =
        first;
    const HRESULT first_read =
        store.Read(first);
    if (first_read !=
        HRESULT_FROM_WIN32(
            ERROR_FILE_NOT_FOUND)) {
        std::cerr
            << "Unexpected initial Broker "
               "store read hr=0x"
            << std::hex
            << gsl::narrow_cast<
                unsigned long>(
                first_read)
            << std::dec
            << '\n';
    }
    QIQI_TEST_CHECK(
        first_read ==
        HRESULT_FROM_WIN32(
            ERROR_FILE_NOT_FOUND));
    QIQI_TEST_CHECK(
        first.revision ==
            uninitialized_output.revision &&
        first.value.page_size ==
            uninitialized_output.value.page_size);
    QIQI_TEST_CHECK(
        store.Initialize(first) == S_OK);
    CheckWindowsSearchPackageAccess(
        subkey);
    QIQI_TEST_CHECK(
        first.revision != 0);
    QIQI_TEST_CHECK(
        qiqi::ValidateImeSkinCatalog(
            first.skin_catalog) == S_OK);
    std::vector<uint8_t> reader_payload;
    trace::Result reader_trace;
    QIQI_TEST_CHECK(reader.Read(first.revision, reader_payload, reader_trace) == S_FALSE);

    QiQiConfig changed =
        first.value;
    changed.page_size = 9;
    changed.phrase_char_selection = true;
    changed.ime_skin_id =
        ImeSkinId::PeachBlossom;
    changed.candidate_font_family =
        L"Microsoft YaHei UI";
    const trace::Context save_trace =
        trace::CreateContext();
    const GUID save_activity =
        trace::CreateContext()
            .caller_activity_id;
    QIQI_TEST_CHECK(
        trace::IsValid(save_trace));
    QIQI_TEST_CHECK(
        save_activity != GUID_NULL);
    qiqi::config::Snapshot saved;
    QIQI_TEST_CHECK(
        store.Save(
            first.revision,
            changed,
            save_trace,
            save_activity,
            saved) == S_OK);
    QIQI_TEST_CHECK(
        saved.revision >
        first.revision);
    QIQI_TEST_CHECK(reader.Read(first.revision, reader_payload, reader_trace) == S_OK);
    qiqi::config::Snapshot reader_snapshot;
    QIQI_TEST_CHECK(qiqi::config::DecodeSnapshot(reader_payload, reader_snapshot) == S_OK);
    QIQI_TEST_CHECK(reader_snapshot.revision == saved.revision && reader_trace.revision == saved.revision);
    CheckEqual(saved.value, reader_snapshot.value);
    QIQI_TEST_CHECK(reader.Save({saved.revision, first.value}, save_trace, reader_payload, reader_trace) ==
        E_ACCESSDENIED);
    QIQI_TEST_CHECK(reader.Reset(saved.revision, save_trace, reader_payload, reader_trace) == E_ACCESSDENIED);
    CheckReaderInterface(reader, saved.revision);
    QIQI_TEST_CHECK(reader.Read(saved.revision, reader_payload, reader_trace) == S_FALSE);
    CheckEqual(saved.value, changed);
    QIQI_TEST_CHECK(
        saved.commit_trace_id ==
        save_trace.trace_id);
    QIQI_TEST_CHECK(
        saved.commit_activity_id ==
        save_activity);
    QIQI_TEST_CHECK(
        saved.commit_revision ==
        saved.revision);

    const auto unchanged = saved;
    const trace::Context conflict_trace =
        trace::CreateContext();
    const GUID conflict_activity =
        trace::CreateContext()
            .caller_activity_id;
    QIQI_TEST_CHECK(
        store.Save(
            first.revision,
            QiQiConfig{},
            conflict_trace,
            conflict_activity,
            saved) ==
        HRESULT_FROM_WIN32(
            ERROR_REVISION_MISMATCH));
    QIQI_TEST_CHECK(
        saved.revision ==
        unchanged.revision);
    CheckEqual(saved.value, unchanged.value);
    QIQI_TEST_CHECK(
        saved.commit_trace_id ==
        save_trace.trace_id);
    QIQI_TEST_CHECK(
        saved.commit_activity_id ==
        save_activity);

    std::atomic<int> successes{0};
    std::atomic<int> conflicts{0};
    const uint64_t concurrent_revision =
        saved.revision;
    QiQiConfig left = saved.value;
    QiQiConfig right = saved.value;
    left.page_size = 6;
    right.page_size = 7;
    const auto save_once =
        [&](QiQiConfig value,
            const trace::Context trace,
            const GUID activity) {
            qiqi::config::Snapshot output;
            const HRESULT result =
                store.Save(
                    concurrent_revision,
                    value,
                    trace,
                    activity,
                    output);
            if (result == S_OK) {
                ++successes;
            } else if (
                result ==
                HRESULT_FROM_WIN32(
                    ERROR_REVISION_MISMATCH)) {
                ++conflicts;
            } else {
                QIQI_TEST_CHECK(
                    result == S_OK);
            }
        };
    {
        std::jthread left_thread(
            save_once,
                left,
                trace::CreateContext(),
                trace::CreateContext()
                    .caller_activity_id);
        std::jthread right_thread(
            save_once,
                right,
                trace::CreateContext(),
                trace::CreateContext()
                    .caller_activity_id);
    }
    QIQI_TEST_CHECK(successes == 1);
    QIQI_TEST_CHECK(conflicts == 1);

    QIQI_TEST_CHECK(
        store.Read(saved) == S_OK);
    QIQI_TEST_CHECK(
        saved.commit_trace_id !=
        GUID_NULL);
    QIQI_TEST_CHECK(
        saved.commit_activity_id !=
        GUID_NULL);
    QIQI_TEST_CHECK(
        saved.commit_revision ==
        saved.revision);
    auto commit_trace =
        saved.commit_trace_id;
    auto commit_activity =
        saved.commit_activity_id;
    const auto directory =
        std::filesystem::temp_directory_path() /
        L"QiQiIME_BrokerStore";
    QIQI_TEST_CHECK(
        store.PublishSyncDirectory(
            saved.revision,
            directory,
            trace::CreateContext(),
            trace::CreateContext()
                .caller_activity_id,
            saved) == S_OK);
    QIQI_TEST_CHECK(
        saved.commit_revision ==
        saved.revision);
    QIQI_TEST_CHECK(
        saved.commit_trace_id !=
        commit_trace);
    commit_trace =
        saved.commit_trace_id;
    commit_activity =
        saved.commit_activity_id;
    const uint64_t before_noop_publish =
        saved.revision;
    QIQI_TEST_CHECK(
        store.PublishSyncDirectory(
            saved.revision,
            directory,
            trace::CreateContext(),
            trace::CreateContext()
                .caller_activity_id,
            saved) == S_OK);
    QIQI_TEST_CHECK(
        saved.revision ==
        before_noop_publish);
    QIQI_TEST_CHECK(
        saved.commit_trace_id ==
        commit_trace);
    QIQI_TEST_CHECK(
        saved.commit_activity_id ==
        commit_activity);
    std::filesystem::path published;
    QIQI_TEST_CHECK(
        qiqi::LoadUserDictSyncDirectory(
            published,
            subkey.c_str()) == S_OK);
    QIQI_TEST_CHECK(
        published == directory);
    const auto primary_directory =
        std::filesystem::temp_directory_path() /
        L"QiQiIME_PrimarySnapshot";
    QIQI_TEST_CHECK(
        store.PublishSyncDirectory(
            saved.revision,
            qiqi::SharedDictionaryKind::SystemPrimaryDictionary,
            primary_directory,
            trace::CreateContext(),
            trace::CreateContext()
                .caller_activity_id,
            saved) == S_OK);
    QIQI_TEST_CHECK(
        saved.primary_dict_sync_directory ==
            primary_directory);
    std::filesystem::path published_primary;
    QIQI_TEST_CHECK(
        qiqi::LoadSharedDictionarySyncDirectory(
            qiqi::SharedDictionaryKind::SystemPrimaryDictionary,
            published_primary,
            subkey.c_str()) == S_OK);
    QIQI_TEST_CHECK(
        published_primary == primary_directory);

    const uint64_t before_reset =
        saved.revision;
    QIQI_TEST_CHECK(
        store.Reset(
            before_reset,
            trace::CreateContext(),
            trace::CreateContext()
                .caller_activity_id,
            saved) == S_OK);
    QIQI_TEST_CHECK(
        saved.revision >
        before_reset);
    CheckEqual(saved.value, QiQiConfig{});

    qiqi::broker::ConfigStore restarted(
        subkey);
    qiqi::config::Snapshot after_restart;
    QIQI_TEST_CHECK(
        restarted.Read(after_restart) ==
        S_OK);
    QIQI_TEST_CHECK(
        after_restart.commit_trace_id ==
        saved.commit_trace_id);
    QIQI_TEST_CHECK(
        after_restart.commit_activity_id ==
        saved.commit_activity_id);
    QIQI_TEST_CHECK(
        after_restart.commit_revision ==
        saved.commit_revision);

    const wchar_t* previous_override =
        qiqi::HasConfigRegistrySubKeyOverride()
            ? qiqi::
                GetActiveConfigRegistrySubKey()
            : nullptr;
    qiqi::SetConfigRegistrySubKeyOverrideForTest(
        subkey.c_str());
    const auto restore_override =
        gsl::finally([previous_override]() noexcept {
            qiqi::SetConfigRegistrySubKeyOverrideForTest(
                previous_override);
        });
    qiqi::config::Snapshot registry_snapshot;
    QIQI_TEST_CHECK(
        qiqi::config::
            ReadSnapshotFromRegistry(
                registry_snapshot) ==
        S_OK);
    QIQI_TEST_CHECK(
        registry_snapshot.revision ==
        after_restart.revision);
    QIQI_TEST_CHECK(
        qiqi::config::CachedRevision() ==
        registry_snapshot.revision);
    CheckEqual(
        registry_snapshot.value,
        after_restart.value);
    QIQI_TEST_CHECK(
        registry_snapshot.skin_catalog.id ==
        after_restart.skin_catalog.id);

    const auto restore_route =
        gsl::finally([]() noexcept {
            qiqi::config::
                SetConfigReadRouteOverrideForTest(
                    std::nullopt);
        });
    const auto check_async_mutation_denied =
        [](const auto& submit) {
            std::promise<HRESULT>
                async_rejection;
            auto rejection_result =
                async_rejection
                    .get_future();
            QIQI_TEST_CHECK(
                submit(
                    [&async_rejection](
                        HRESULT result,
                        const qiqi::
                            config::
                                Snapshot&) {
                        async_rejection
                            .set_value(
                                result);
                    }) == S_OK);
            QIQI_TEST_CHECK(
                rejection_result.wait_for(
                    std::chrono::seconds(
                        5)) ==
                std::future_status::ready);
            QIQI_TEST_CHECK(
                rejection_result.get() ==
                E_ACCESSDENIED);
        };
    const auto check_local_mutations_denied =
        [&](const qiqi::config::
                    SaveRequest& save_request) {
            qiqi::config::Snapshot rejected;
            const qiqi::config::
                SyncDirectoryRequest
                    sync_request{
                        .expected_revision =
                            save_request
                                .expected_revision,
                        .directory =
                            std::filesystem::
                                temp_directory_path() /
                            L"qiqi-config-"
                            L"route-denied",
                    };
            QIQI_TEST_CHECK(
                qiqi::config::
                    SaveSnapshot(
                        save_request,
                        rejected) ==
                E_ACCESSDENIED);
            QIQI_TEST_CHECK(
                qiqi::config::
                    ResetSnapshot(
                        save_request
                            .expected_revision,
                        rejected) ==
                E_ACCESSDENIED);
            QIQI_TEST_CHECK(
                qiqi::config::
                    PublishSyncDirectory(
                        sync_request,
                        rejected) ==
                E_ACCESSDENIED);
            check_async_mutation_denied(
                [&](auto completion) {
                    return qiqi::config::
                        SaveSnapshotAsync(
                            save_request,
                            std::move(
                                completion));
                });
            check_async_mutation_denied(
                [&](auto completion) {
                    return qiqi::config::
                        ResetSnapshotAsync(
                            save_request
                                .expected_revision,
                            std::move(
                                completion));
                });
            check_async_mutation_denied(
                [&](auto completion) {
                    return qiqi::config::
                        PublishSyncDirectoryAsync(
                            sync_request,
                            std::move(
                                completion));
                });
        };
    qiqi::config::
        SetConfigReadRouteOverrideForTest(
            qiqi::config::ConfigReadRoute::
                AppContainerRegistry);
    qiqi::config::Snapshot registry_sync;
    QIQI_TEST_CHECK(
        qiqi::config::ReadSnapshot(
            registry_sync) == S_OK);
    QIQI_TEST_CHECK(
        registry_sync.revision ==
        after_restart.revision);
    std::promise<std::pair<
        HRESULT,
        qiqi::config::Snapshot>>
        async_route;
    auto async_result =
        async_route.get_future();
    QIQI_TEST_CHECK(
        qiqi::config::ReadSnapshotAsync(
            [&async_route](
                HRESULT result,
                const qiqi::config::
                    Snapshot& snapshot) {
                async_route.set_value(
                    {result, snapshot});
            }) == S_OK);
    QIQI_TEST_CHECK(
        async_result.wait_for(
            std::chrono::seconds(5)) ==
        std::future_status::ready);
    const auto [async_hr,
                async_snapshot] =
        async_result.get();
    QIQI_TEST_CHECK(
        async_hr == S_OK &&
        async_snapshot.revision ==
            after_restart.revision);
    check_local_mutations_denied(
        qiqi::config::SaveRequest{
                .expected_revision =
                    after_restart.revision,
                .value =
                    after_restart.value,
            });

    qiqi::config::
        SetConfigReadRouteOverrideForTest(
            qiqi::config::ConfigReadRoute::
                BuiltinDefaults);
    qiqi::config::Snapshot builtin_sync;
    QIQI_TEST_CHECK(
        qiqi::config::ReadSnapshot(
            builtin_sync) == S_OK);
    CheckEqual(
        builtin_sync.value,
        QiQiConfig{});
    QIQI_TEST_CHECK(
        builtin_sync.revision == 0 &&
        builtin_sync.skin_catalog.id ==
            L"builtin-v1");
    std::promise<std::pair<
        HRESULT,
        qiqi::config::Snapshot>>
        builtin_async_route;
    auto builtin_async_result =
        builtin_async_route.get_future();
    QIQI_TEST_CHECK(
        qiqi::config::ReadSnapshotAsync(
            [&builtin_async_route](
                HRESULT result,
                const qiqi::config::
                    Snapshot& snapshot) {
                builtin_async_route.set_value(
                    {result, snapshot});
            }) == S_OK);
    QIQI_TEST_CHECK(
        builtin_async_result.wait_for(
            std::chrono::seconds(5)) ==
        std::future_status::ready);
    const auto [builtin_async_hr,
                builtin_async_snapshot] =
        builtin_async_result.get();
    QIQI_TEST_CHECK(
        builtin_async_hr == S_OK &&
        builtin_async_snapshot.revision ==
            0);
    CheckEqual(
        builtin_async_snapshot.value,
        QiQiConfig{});
    QIQI_TEST_CHECK(
        builtin_async_snapshot
            .user_dict_sync_directory
            .empty() &&
        builtin_async_snapshot
            .commit_trace_id ==
            GUID_NULL &&
        builtin_async_snapshot
            .commit_activity_id ==
            GUID_NULL &&
        builtin_async_snapshot
                .commit_revision ==
            0);
    check_local_mutations_denied(
        qiqi::config::SaveRequest{
                .expected_revision =
                    after_restart.revision,
                .value = QiQiConfig{},
            });

    QIQI_TEST_CHECK(
        store.PublishSyncDirectory(
            saved.revision,
            L"relative",
            saved) == E_INVALIDARG);
    std::cout
        << "[PASS] Config broker store "
           "tests succeeded.\n";
    return 0;
}
