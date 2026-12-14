// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lpactoken.h"
#include "common/platform/brokerctrl.h"
#include "common/support/RAII.h"

#include <windows.h>
#include <sddl.h>
#include <gsl/gsl>

#include <array>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>

namespace {

std::wstring SubkeyArgument(
    std::span<wchar_t* const> arguments) {
    constexpr std::wstring_view prefix =
        L"--store-subkey=";
    for (size_t index = 3;
         index < arguments.size();
         ++index) {
        const std::wstring_view value(
            gsl::at(
                arguments,
                gsl::narrow_cast<
                    std::ptrdiff_t>(
                    index)));
        if (value.starts_with(prefix)) {
            return std::wstring(
                value.substr(
                    prefix.size()));
        }
    }
    return {};
}

std::wstring CommandLine(
    std::span<wchar_t* const> arguments) {
    std::wstring command;
    for (size_t index = 1;
         index < arguments.size();
         ++index) {
        if (index > 1) {
            command += L" ";
        }
        command += L"\"";
        command +=
            gsl::at(
                arguments,
                gsl::narrow_cast<
                    std::ptrdiff_t>(
                    index));
        command += L"\"";
    }
    return command;
}

int LaunchLowProcess(
    std::span<wchar_t* const> arguments,
    bool run_probe,
    bool write_probe) {
    std::wstring command =
        CommandLine(arguments);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(STARTUPINFOW);
    DWORD flags = CREATE_SUSPENDED | CREATE_NO_WINDOW;
    constexpr std::array standard_handles{STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    std::array<qiqi::ScopedKernelHandle, standard_handles.size()> output_handles;
    qiqi::ScopedKernelHandle caller;
    std::array<HANDLE, standard_handles.size() + 1> inherited{};
    qiqi::ScopedLocalAlloc attribute_storage;
    const auto release_attributes = gsl::finally([&]() noexcept {
        if (startup.lpAttributeList) ::DeleteProcThreadAttributeList(startup.lpAttributeList);
    });
    if (run_probe) {
        const HANDLE parent = ::GetCurrentProcess();
        for (size_t i = 0; i < standard_handles.size(); ++i) {
            if (!::DuplicateHandle(parent, ::GetStdHandle(standard_handles.at(i)), parent,
                    output_handles.at(i).Put(), 0, TRUE, DUPLICATE_SAME_ACCESS)) {
                std::cerr << "DuplicateHandle for probe output error=" << ::GetLastError() << '\n';
                return 1;
            }
            inherited.at(i) = output_handles.at(i).Get();
        }
        if (write_probe) {
            caller = qiqi::test::CaptureLpacTestToken(L"lpacCom");
            if (!caller) return 1;
            if (!::SetHandleInformation(caller.Get(), HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) {
                std::cerr << "LPAC test token inheritance failed: " << ::GetLastError() << '\n';
                return 1;
            }
            inherited.back() = caller.Get();
            command += L" " + std::to_wstring(reinterpret_cast<uintptr_t>(caller.Get()));
        }
        const auto child_handles = std::span(inherited).first(write_probe ? inherited.size() : output_handles.size());
        SIZE_T size = 0;
        ::InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        const DWORD sizing_error = ::GetLastError();
        if (sizing_error != ERROR_INSUFFICIENT_BUFFER || size == 0) {
            std::cerr << "Probe attribute list sizing error=" << sizing_error << '\n';
            return 1;
        }
        attribute_storage.Reset(::LocalAlloc(LMEM_FIXED, size));
        if (!attribute_storage) {
            std::cerr << "LocalAlloc for probe attributes error=" << ::GetLastError() << '\n';
            return 1;
        }
        const auto attributes = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attribute_storage.Get());
        if (!::InitializeProcThreadAttributeList(attributes, 1, 0, &size)) {
            std::cerr << "InitializeProcThreadAttributeList error=" << ::GetLastError() << '\n';
            return 1;
        }
        startup.lpAttributeList = attributes;
        if (!::UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                child_handles.data(), child_handles.size_bytes(), nullptr, nullptr)) {
            std::cerr << "UpdateProcThreadAttribute error=" << ::GetLastError() << '\n';
            return 1;
        }
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdOutput = gsl::at(inherited, 0);
        startup.StartupInfo.hStdError = gsl::at(inherited, 1);
        flags |= EXTENDED_STARTUPINFO_PRESENT;
    }
    PROCESS_INFORMATION process{};
    if (!::CreateProcessW(
            gsl::at(arguments, 1),
            command.data(),
            nullptr,
            nullptr,
            run_probe ? TRUE : FALSE,
            flags,
            nullptr,
            nullptr,
            &startup.StartupInfo,
            &process)) {
        std::cerr
            << "CreateProcessW error="
            << ::GetLastError()
            << '\n';
        return 1;
    }
    const qiqi::ScopedKernelHandle
        process_handle(process.hProcess);
    const qiqi::ScopedKernelHandle
        thread_handle(process.hThread);
    bool leave_running_or_exited = false;
    const auto stop_on_failure = gsl::finally([&]() noexcept {
        if (!leave_running_or_exited && !::TerminateProcess(process_handle.Get(), 1)) {
            const DWORD error = ::GetLastError();
            if (::WaitForSingleObject(process_handle.Get(), 0) != WAIT_OBJECT_0) {
                std::fprintf(stderr, "Test child cleanup failed (pid=%lu, error=%lu)\n",
                    process.dwProcessId, error);
            }
        }
    });
    qiqi::ScopedKernelHandle token;
    if (!::OpenProcessToken(
            process_handle.Get(),
            TOKEN_QUERY |
                TOKEN_ADJUST_DEFAULT,
            token.Put())) {
        std::cerr
            << "OpenProcessToken error="
            << ::GetLastError()
            << '\n';
        return 1;
    }
    PSID low_sid = nullptr;
    if (!::ConvertStringSidToSidW(
            L"S-1-16-4096",
            &low_sid)) {
        std::cerr
            << "ConvertStringSidToSidW error="
            << ::GetLastError()
            << '\n';
        return 1;
    }
    const std::unique_ptr<
        void,
        decltype([](
            void* value) noexcept {
            ::LocalFree(
                value);
        })> sid_owner(low_sid);
    TOKEN_MANDATORY_LABEL label{
        .Label = {
            .Sid = low_sid,
            .Attributes =
                SE_GROUP_INTEGRITY}};
    if (!::SetTokenInformation(
            token.Get(),
            TokenIntegrityLevel,
            &label,
            sizeof(label) +
                ::GetLengthSid(low_sid))) {
        std::cerr
            << "SetTokenInformation error="
            << ::GetLastError()
            << '\n';
        return 1;
    }
    DWORD integrity_rid = 0;
    const HRESULT integrity_result =
        qiqi::config::TokenIntegrityRid(
            token.Get(),
            integrity_rid);
    if (FAILED(integrity_result) ||
        integrity_rid !=
            SECURITY_MANDATORY_LOW_RID) {
        std::cerr
            << "Broker token integrity "
               "verification failed hr="
            << std::hex
            << gsl::narrow_cast<
                unsigned long>(
                    integrity_result)
            << std::dec
            << " rid="
            << integrity_rid
            << '\n';
        return 1;
    }
    if (::ResumeThread(
            thread_handle.Get()) ==
        (std::numeric_limits<DWORD>::max)()) {
        std::cerr
            << "ResumeThread error="
            << ::GetLastError()
            << '\n';
        return 1;
    }

    if (run_probe) {
        const DWORD wait = ::WaitForSingleObject(process_handle.Get(), 15'000);
        if (wait != WAIT_OBJECT_0) {
            const DWORD error = wait == WAIT_FAILED ? ::GetLastError() : ERROR_TIMEOUT;
            std::cerr << "Low probe wait failed (wait=" << wait << ", error=" << error << ")\n";
            return 1;
        }
        leave_running_or_exited = true;
        DWORD exit_code = 0;
        if (!::GetExitCodeProcess(process_handle.Get(), &exit_code)) {
            std::cerr << "GetExitCodeProcess for Low probe error=" << ::GetLastError() << '\n';
            return 1;
        }
        return gsl::narrow_cast<int>(exit_code);
    }

    const auto executable = std::filesystem::path(gsl::at(arguments, 1)).filename();
    const bool reader = ::_wcsicmp(executable.c_str(),
        qiqi::config::BrokerExecutableName(qiqi::config::BrokerEndpoint::Reader)) == 0;
    const std::wstring ready_name =
        qiqi::config::
            BrokerSessionObjectName(
                L"ConfigBrokerReady",
                SubkeyArgument(arguments),
                reader ? qiqi::config::BrokerEndpoint::Reader : qiqi::config::BrokerEndpoint::Desktop);
    for (int attempt = 0;
         attempt < 300;
         ++attempt) {
        const qiqi::ScopedKernelHandle ready(
            ::OpenEventW(
                SYNCHRONIZE,
                FALSE,
                ready_name.c_str()));
        if (ready) {
            const DWORD wait =
                ::WaitForSingleObject(
                    ready.Get(),
                    0);
            if (wait == WAIT_OBJECT_0) {
                leave_running_or_exited = true;
                std::wcout
                    << process.dwProcessId
                    << L"\n";
                return 0;
            }
            if (wait == WAIT_FAILED) {
                std::cerr
                    << "WaitForSingleObject "
                       "ready error="
                    << ::GetLastError()
                    << '\n';
                return 1;
            }
        } else if (
            ::GetLastError() !=
            ERROR_FILE_NOT_FOUND) {
            std::cerr
                << "OpenEventW error="
                << ::GetLastError()
                << '\n';
            return 1;
        }
        const DWORD process_wait =
            ::WaitForSingleObject(
                process.hProcess,
                0);
        if (process_wait ==
            WAIT_OBJECT_0) {
            leave_running_or_exited = true;
            DWORD exit_code = 0;
            std::ignore =
                ::GetExitCodeProcess(
                    process.hProcess,
                    &exit_code);
            std::cerr
                << "Broker exited during "
                   "startup with code "
                << exit_code
                << '\n';
            return 1;
        }
        if (process_wait ==
            WAIT_FAILED) {
            std::cerr
                << "WaitForSingleObject "
                   "process error="
                << ::GetLastError()
                << '\n';
            return 1;
        }
        ::Sleep(50);
    }
    std::cerr
        << "Broker ready event timed out\n";
    return 1;
}

int PrintUsage() {
    std::wcerr << L"usage: qiqi_broker_launchlow.exe Broker.exe -Embedding [--store-subkey=KEY]\n"
                  L"       qiqi_broker_launchlow.exe qiqi_broker_probe.exe --reader-revision | --wake-writer KEY\n"
                  L"       qiqi_broker_launchlow.exe <test producer> --relay-quick-settings KEY REVISION PAGE_SIZE [STATUS_BAR]\n"
                  L"       qiqi_broker_launchlow.exe <test producer> --relay-phrase KEY CODE WORD\n"
                  L"       qiqi_broker_launchlow.exe <test producer> --relay-uwp-files KEY DIRECTORY\n";
    return 2;
}

} // namespace

int wmain(
    int argc,
    wchar_t** argv) {
    constexpr int kReadProbeArgCount = 3;
    constexpr size_t kWakeProbeArgCount = 4;
    constexpr size_t kFileProbeArgCount = 5;
    constexpr size_t kWriteProbeArgCount = 6;
    constexpr size_t kBatchWriteProbeArgCount = kWriteProbeArgCount + 1;
    constexpr size_t kChildImageIndex = 1;
    constexpr size_t kChildModeIndex = 2;
    if (argc < kReadProbeArgCount ||
        !argv) {
        return PrintUsage();
    }
    const std::span<wchar_t* const>
        arguments(
            argv,
            gsl::narrow_cast<size_t>(
                argc));
    try {
        const std::wstring_view mode(gsl::at(arguments, kChildModeIndex));
        const auto filename = std::filesystem::path(gsl::at(arguments, kChildImageIndex)).filename();
        const bool read_probe = ((arguments.size() == kReadProbeArgCount && mode == L"--reader-revision") ||
            (arguments.size() == kWakeProbeArgCount && mode == L"--wake-writer")) &&
            ::_wcsicmp(filename.c_str(), L"qiqi_broker_probe.exe") == 0;
        const bool quick_settings_probe = mode == L"--relay-quick-settings" &&
            (arguments.size() == kWriteProbeArgCount || arguments.size() == kBatchWriteProbeArgCount);
        const bool phrase_probe = mode == L"--relay-phrase" && arguments.size() == kWriteProbeArgCount;
        const bool file_probe = mode == L"--relay-uwp-files" && arguments.size() == kFileProbeArgCount;
        const bool write_probe = (quick_settings_probe || phrase_probe || file_probe) &&
            ::_wcsicmp(filename.c_str(), qiqi::config::BrokerExecutableName(qiqi::config::BrokerEndpoint::Reader)) == 0;
        const bool run_probe = read_probe || write_probe;
        if (mode != L"-Embedding" && !run_probe) return PrintUsage();
        return LaunchLowProcess(arguments, run_probe, write_probe);
    } catch (
        const std::exception& error) {
        std::cerr
            << "Low test process launch failed: "
            << error.what()
            << '\n';
        return 1;
    }
}
