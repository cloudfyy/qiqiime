// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "broker/cfgnotify.h"
#include "broker/runtime.h"
#include "common/config/cfgreg.h"
#include "common/log/logger.h"
#include "common/platform/brokerctrl.h"
#include "common/platform/datapath.h"
#include "common/platform/fileutil.h"
#include "common/support/RAII.h"

#include <gsl/gsl>
#include <sddl.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

namespace qiqi::broker {
namespace {

using config::BrokerEndpoint;
constexpr DWORD kServiceSessionId = 0;
constexpr DWORD kWin32ImagePathFlags = 0;
constexpr DWORD kProcessCheckWaitMs = 0;
constexpr DWORD kMaxPipeInstances = 1;
constexpr DWORD kExclusivePipeShareMode = 0;
constexpr DWORD kPullWaitMs = 20'000;
constexpr DWORD kTransferWaitMs = 3'000;
constexpr DWORD kLauncherWakeStartupGraceMs =
    10'000;

struct UserToken {
    TOKEN_USER user{};
    std::array<BYTE, SECURITY_MAX_SID_SIZE> storage{};
};

HRESULT ReadUser(HANDLE token, UserToken& user) noexcept {
    DWORD written = 0;
    if (!::GetTokenInformation(token, TokenUser, &user, sizeof(user), &written)) return LastErrorToHResult();
    return ::IsValidSid(user.user.User.Sid) ? S_OK : HRESULT_FROM_WIN32(ERROR_INVALID_SID);
}

std::wstring PipeName(std::wstring_view subkey) {
    constexpr std::wstring_view local_prefix = L"Local\\";
    const auto name = config::BrokerSessionObjectName(L"ConfigBrokerWritePull", subkey);
    return L"\\\\.\\pipe\\" + name.substr(local_prefix.size());
}

HRESULT OpenCurrentToken(ScopedKernelHandle& token) noexcept {
    return ::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, token.Put()) ? S_OK : LastErrorToHResult();
}

HRESULT ValidatePeer(HANDLE pipe, BrokerEndpoint peer) {
    ULONG pid = 0;
    ULONG session = 0;
    const bool writer = peer == BrokerEndpoint::Desktop;
    if (!(writer ? ::GetNamedPipeClientProcessId(pipe, &pid) : ::GetNamedPipeServerProcessId(pipe, &pid)) ||
        !(writer ? ::GetNamedPipeClientSessionId(pipe, &session) : ::GetNamedPipeServerSessionId(pipe, &session))) {
        return LastErrorToHResult();
    }
    DWORD local_session = 0;
    if (!::ProcessIdToSessionId(::GetCurrentProcessId(), &local_session)) return LastErrorToHResult();
    if (session != local_session || session == kServiceSessionId || pid == ::GetCurrentProcessId()) return E_ACCESSDENIED;

    const ScopedKernelHandle process(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
    if (!process) return LastErrorToHResult();
    ScopedKernelHandle own_token, peer_token;
    HRESULT result = OpenCurrentToken(own_token);
    if (FAILED(result)) return result;
    if (!::OpenProcessToken(process.Get(), TOKEN_QUERY, peer_token.Put())) return LastErrorToHResult();
    result = config::RequireUnelevatedDesktopToken(peer_token.Get(),
        writer ? SECURITY_MANDATORY_MEDIUM_RID : SECURITY_MANDATORY_LOW_RID);
    if (FAILED(result)) return result;
    UserToken own_user, peer_user;
    if (FAILED(result = ReadUser(own_token.Get(), own_user))) return result;
    if (FAILED(result = ReadUser(peer_token.Get(), peer_user))) return result;
    if (!::EqualSid(own_user.user.User.Sid, peer_user.user.User.Sid)) return E_ACCESSDENIED;

    std::wstring image(kWin32PathBufferChars, L'\0');
    DWORD size = gsl::narrow_cast<DWORD>(image.size());
    if (!::QueryFullProcessImageNameW(process.Get(), kWin32ImagePathFlags, image.data(), &size)) {
        return LastErrorToHResult();
    }
    image.resize(size);
    std::wstring own_image(kWin32PathBufferChars, L'\0');
    size = ::GetModuleFileNameW(nullptr, own_image.data(), gsl::narrow_cast<DWORD>(own_image.size()));
    if (size == 0) return LastErrorToHResult();
    if (size >= own_image.size()) return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    own_image.resize(size);
    const auto expected = std::filesystem::path(own_image).parent_path() / config::BrokerExecutableName(peer);
    const int compare = ::CompareStringOrdinal(image.data(), gsl::narrow_cast<int>(image.size()),
        expected.c_str(), gsl::narrow_cast<int>(expected.native().size()), TRUE);
    if (compare == 0) return LastErrorToHResult();
    if (compare != CSTR_EQUAL) return E_ACCESSDENIED;
    const DWORD alive = ::WaitForSingleObject(process.Get(), kProcessCheckWaitMs);
    if (alive == WAIT_FAILED) return LastErrorToHResult();
    return alive == WAIT_TIMEOUT ? S_OK : HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE);
}

HRESULT CreatePullPipe(const std::wstring& name, ScopedFileHandle& pipe) {
    ScopedKernelHandle token;
    HRESULT result = OpenCurrentToken(token);
    if (FAILED(result)) return result;
    if (FAILED(result = config::RequireUnelevatedDesktopToken(token.Get(), SECURITY_MANDATORY_LOW_RID))) return result;
    UserToken owner;
    if (FAILED(result = ReadUser(token.Get(), owner))) return result;
    LPWSTR raw_sid = nullptr;
    if (!::ConvertSidToStringSidW(owner.user.User.Sid, &raw_sid)) return LastErrorToHResult();
    const ScopedLocalAlloc sid(raw_sid);
    const std::wstring sddl = std::wstring(L"D:P(A;;GA;;;SY)(A;;GA;;;") + raw_sid + L")";
    PSECURITY_DESCRIPTOR raw = nullptr;
    if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &raw, nullptr)) {
        return LastErrorToHResult();
    }
    const ScopedLocalAlloc descriptor(raw);
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), raw, FALSE};
    pipe.Reset(::CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_REJECT_REMOTE_CLIENTS,
        kMaxPipeInstances, gsl::narrow_cast<DWORD>(cfgproto::kMaxFrameBytes),
        gsl::narrow_cast<DWORD>(cfgproto::kMaxReceiptBytes), kTransferWaitMs, &attributes));
    return pipe ? S_OK : LastErrorToHResult();
}

HRESULT WaitForIo(HANDLE pipe, DWORD timeout, DWORD& transferred, const auto& start) noexcept {
    const ScopedKernelHandle event(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event) return LastErrorToHResult();
    OVERLAPPED pending{};
    pending.hEvent = event.Get();
    if (start(&pending)) {
        return ::GetOverlappedResult(pipe, &pending, &transferred, FALSE) ? S_OK : LastErrorToHResult();
    }
    const DWORD error = ::GetLastError();
    if (error != ERROR_IO_PENDING) return Win32ErrorToHResult(error, E_UNEXPECTED);
    const DWORD wait = ::WaitForSingleObject(event.Get(), timeout);
    if (wait == WAIT_OBJECT_0) {
        return ::GetOverlappedResult(pipe, &pending, &transferred, FALSE) ? S_OK : LastErrorToHResult();
    }
    const HRESULT result = wait == WAIT_FAILED ? LastErrorToHResult()
        : wait == WAIT_TIMEOUT ? HRESULT_FROM_WIN32(ERROR_TIMEOUT) : E_UNEXPECTED;
    if (!::CancelIoEx(pipe, &pending)) {
        const DWORD cancel = ::GetLastError();
        if (cancel != ERROR_NOT_FOUND) {
            std::ignore = log::CheckHResult(Win32ErrorToHResult(cancel, E_UNEXPECTED), "Write pull: CancelIoEx");
        }
    }
    // The overlapped operation must finish before its buffer and event go out of scope.
    if (!::GetOverlappedResult(pipe, &pending, &transferred, TRUE)) {
        const DWORD completion = ::GetLastError();
        if (completion != ERROR_OPERATION_ABORTED) {
            std::ignore = log::CheckHResult(Win32ErrorToHResult(completion, E_UNEXPECTED), "Write pull: cancelled I/O");
        }
    }
    return result;
}

HRESULT ReadFrame(HANDLE pipe, std::span<uint8_t> frame, size_t& received) noexcept {
    received = 0;
    DWORD transferred = 0;
    const auto size = gsl::narrow_cast<DWORD>(frame.size());
    const HRESULT result = WaitForIo(pipe, kTransferWaitMs, transferred, [&](OVERLAPPED* pending) noexcept {
        return ::ReadFile(pipe, frame.data(), size, nullptr, pending);
    });
    if (FAILED(result)) return result;
    if (transferred == 0 || transferred > size) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    received = transferred;
    return S_OK;
}

HRESULT WriteFrame(HANDLE pipe, std::span<const uint8_t> frame) noexcept {
    DWORD transferred = 0;
    const auto size = gsl::narrow_cast<DWORD>(frame.size());
    const HRESULT result = WaitForIo(pipe, kTransferWaitMs, transferred, [&](OVERLAPPED* pending) noexcept {
        return ::WriteFile(pipe, frame.data(), size, nullptr, pending);
    });
    return FAILED(result) || transferred == size ? result : HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
}

HRESULT ExchangeWriteFrame(std::wstring_view store_subkey, std::span<const uint8_t> frame,
    std::span<uint8_t> response, size_t& received) {
    ScopedFileHandle pipe;
    HRESULT result = CreatePullPipe(PipeName(store_subkey), pipe);
    if (FAILED(result)) return result;
    result =
        config::
            SignalBrokerWriteWakeWithStartupGrace(
                store_subkey,
                kLauncherWakeStartupGraceMs);
    if (FAILED(result)) return result;
    DWORD transferred = 0;
    result = WaitForIo(pipe.Get(), kPullWaitMs, transferred, [&](OVERLAPPED* pending) noexcept {
        return ::ConnectNamedPipe(pipe.Get(), pending);
    });
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_PIPE_CONNECTED)) return result;
    if (FAILED(result = ValidatePeer(pipe.Get(), BrokerEndpoint::Desktop))) return result;
    if (FAILED(result = WriteFrame(pipe.Get(), frame))) return result;
    return ReadFrame(pipe.Get(), response, received);
}

HRESULT CommitWrite(const cfgproto::Request& request, Runtime& writer, cfgproto::Receipt& receipt) noexcept {
    if (const auto* quick = std::get_if<cfgproto::QuickSettingsChange>(&request.value)) {
        cfgproto::QuickSettingReceipt saved;
        const HRESULT result = writer.ApplyQuickSettings(*quick, request.trace, saved);
        if (result == S_OK) receipt = saved;
        return result;
    }
    const auto* mutation = std::get_if<data::Request>(&request.value);
    if (!mutation) return E_UNEXPECTED;
    const bool learning = mutation->mutations.front().kind == data::Kind::PhraseFrequency;
    trace::Result trace_result;
    trace::OperationSpan operation("DataBroker", learning ? "apply-phrase-learning" : "apply-user-dictionary-edit",
        trace::Endpoint::Broker,
        0, request.trace, trace_result);
    if (!operation.Valid()) return operation.Finish(E_INVALIDARG);
    data::Result saved;
    const HRESULT result = writer.ApplyDataMutations(
        *mutation, operation.GetContext(), saved, trace_result, DataMutationSource::RestrictedApp);
    if (result == S_OK && learning) {
        receipt = cfgproto::PhraseLearningReceipt{saved.phrase_frequency_baseline, saved.phrase_frequency_sequence};
    }
    return operation.Finish(result);
}

HRESULT Checked(std::string_view operation, const auto& call) noexcept {
    HRESULT result = E_UNEXPECTED;
    try {
        result = call();
    } catch (const std::bad_alloc&) {
        result = E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        result = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    } catch (const std::system_error& error) {
        result = SystemErrorToHResult(error);
    } catch (...) {
        result = E_UNEXPECTED;
    }
    std::ignore = log::CheckHResult(result, operation);
    return result;
}

std::filesystem::path TestDataPath(std::wstring_view store_subkey, const std::filesystem::path& default_path) {
    if (!default_path.is_absolute()) {
        throw std::system_error(ERROR_PATH_NOT_FOUND, std::system_category(), "Write pull: test store path");
    }
    return default_path.parent_path() / L"broker-pull-fixtures" /
        store_subkey.substr(config::kBrokerWritePullTestPrefix.size()) / default_path.filename();
}

} // namespace

std::filesystem::path WritePullTestPhrasePath(std::wstring_view store_subkey) {
    if (!config::IsBrokerWritePullTestStore(store_subkey)) return {};
    return TestDataPath(store_subkey, GetDefaultPhraseFreqPath());
}

std::filesystem::path WritePullTestUserDictionaryPath(std::wstring_view store_subkey) {
    if (!config::IsBrokerWritePullTestStore(store_subkey)) return {};
    return TestDataPath(store_subkey, GetDefaultUserDictPath());
}

HRESULT ProcessWritePullFrame(std::span<const uint8_t> frame, Runtime& writer, std::vector<uint8_t>& response) noexcept {
    response.clear();
    return Checked("Write pull: frame", [&]() -> HRESULT {
        cfgproto::Frame header;
        const auto domain = writer.UsesInstalledStore() ? cfgproto::FrameDomain::Installed : cfgproto::FrameDomain::Isolated;
        const HRESULT framing = cfgproto::DecodeFrame(frame, cfgproto::FrameKind::Request, header, domain);
        if (FAILED(framing)) return framing;

        response.reserve(cfgproto::kMaxReceiptBytes);
        cfgproto::Receipt receipt;
        cfgproto::Request request;
        HRESULT commit = cfgproto::DecodeRequest(header, request);
        if (FAILED(commit)) {
            std::ignore = log::CheckHResult(
                commit, "Write pull: request decode",
                log::Level::warn, (log::LogContext{log::Keyword::Config}));
        }
        if (commit == S_OK) commit = CommitWrite(request, writer, receipt);
        std::ignore = log::CheckHResult(commit, "Write pull: apply operation");
        return cfgproto::EncodeReceipt(header, commit, receipt, response);
    });
}

HRESULT RelayWriteFrame(const std::wstring& store_subkey, std::span<const uint8_t> frame,
    std::span<uint8_t> response, size_t& received) noexcept {
    received = 0;
    return Checked("Write pull: submit", [&]() -> HRESULT {
        if (!config::SupportsBrokerWriteRelay(store_subkey)) return E_ACCESSDENIED;
        if (response.size() != cfgproto::kMaxReceiptBytes) return E_INVALIDARG;
        cfgproto::Frame header;
        const auto domain = store_subkey.empty() ? cfgproto::FrameDomain::Installed : cfgproto::FrameDomain::Isolated;
        HRESULT result = cfgproto::DecodeFrame(frame, cfgproto::FrameKind::Request, header, domain);
        if (FAILED(result)) return result;

        cfgproto::Request request;
        result = cfgproto::DecodeRequest(header, request);
        const auto reject = [&](HRESULT rejection) -> HRESULT {
            std::ignore = log::CheckHResult(rejection, "Write relay: reject request");
            std::vector<uint8_t> rejected;
            const HRESULT encoded = cfgproto::EncodeReceipt(header, rejection, {}, rejected);
            if (FAILED(encoded)) return encoded;
            std::ranges::copy(rejected, response.begin());
            received = rejected.size();
            return S_OK;
        };
        if (FAILED(result)) return reject(result);

        const auto* quick = std::get_if<cfgproto::QuickSettingsChange>(&request.value);
        trace::Result trace_result;
        trace::OperationSpan operation("ConfigBroker", "relay-write", trace::Endpoint::Broker,
            quick ? quick->expected_revision : 0, request.trace, trace_result);
        if (!operation.Valid()) return operation.Finish(E_UNEXPECTED);

        result = RequireRestrictedAppPersistence(store_subkey.empty() ? nullptr : store_subkey.c_str());
        if (FAILED(result)) {
            std::ignore = operation.Finish(result);
            return reject(result);
        }

        size_t length = 0;
        result = ExchangeWriteFrame(store_subkey, frame, response, length);
        if (FAILED(result)) return operation.Finish(result);
        HRESULT commit = E_PENDING;
        cfgproto::Receipt receipt;
        result = cfgproto::DecodeReceipt(response.first(length), request, commit, receipt);
        if (FAILED(result)) return operation.Finish(result);
        if (const auto* saved = std::get_if<cfgproto::QuickSettingReceipt>(&receipt)) {
            trace_result.revision = saved->committed_revision;
            trace_result.commit_revision = saved->committed_revision;
        }
        std::ignore = operation.Finish(commit);
        received = length;
        return S_OK;
    });
}

HRESULT RequireWritePullWriter(std::wstring_view store_subkey, const Runtime& writer) noexcept {
    if (!config::SupportsBrokerWriteRelay(store_subkey) || !writer.CanWriteConfiguration()) return E_ACCESSDENIED;
    ScopedKernelHandle token;
    const HRESULT opened = OpenCurrentToken(token);
    return FAILED(opened) ? opened : config::RequireUnelevatedDesktopToken(token.Get(), SECURITY_MANDATORY_MEDIUM_RID);
}

HRESULT PullWriteRequest(std::wstring_view store_subkey, Runtime& writer) noexcept {
    return Checked("Write pull: commit", [&]() -> HRESULT {
        HRESULT result = RequireWritePullWriter(store_subkey, writer);
        if (FAILED(result)) return result;
        const auto name = PipeName(store_subkey);
        const ScopedFileHandle pipe(::CreateFileW(name.c_str(), GENERIC_READ | FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES,
            kExclusivePipeShareMode, nullptr, OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
        if (!pipe) {
            const DWORD error = ::GetLastError();
            return error == ERROR_FILE_NOT_FOUND ? S_FALSE : Win32ErrorToHResult(error, E_UNEXPECTED);
        }
        if (FAILED(result = ValidatePeer(pipe.Get(), BrokerEndpoint::Reader))) return result;
        DWORD mode = PIPE_READMODE_MESSAGE;
        if (!::SetNamedPipeHandleState(pipe.Get(), &mode, nullptr, nullptr)) return LastErrorToHResult();
        std::vector<uint8_t> frame(cfgproto::kMaxFrameBytes);
        size_t received = 0;
        if (FAILED(result = ReadFrame(pipe.Get(), frame, received))) return result;
        std::vector<uint8_t> response;
        if (FAILED(result = ProcessWritePullFrame(std::span(frame).first(received), writer, response))) return result;
        return WriteFrame(pipe.Get(), response);
    });
}

} // namespace qiqi::broker
