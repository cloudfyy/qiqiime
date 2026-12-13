// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <objbase.h>
#include <wrl/client.h>

#include <bit>
#include <cstdint>
#include <format>
#include <string>

namespace qiqi::host::activation {

inline constexpr GUID kClassId{
    0x8a0f12aa, 0x2878, 0x41d4, {0xbe, 0xd2, 0x23, 0xc0, 0xbe, 0x07, 0x11, 0xb6}};
inline constexpr GUID kAppId{
    0x7bd7d02d, 0xbc49, 0x4e63, {0xa5, 0x64, 0x7a, 0x71, 0xc0, 0xf2, 0xb1, 0x79}};
inline constexpr DWORD kReplySignature = 0x51414331;

struct Reply {
    DWORD signature = kReplySignature;
    DWORD pid = 0;
    DWORD integrity_rid = 0;
    BOOL elevated = FALSE;
};
static_assert(sizeof(Reply) == 16);

struct ProbeResult {
    HRESULT create = E_PENDING;
    HRESULT read = E_PENDING;
    Reply server;
};

inline ProbeResult Probe() noexcept {
    ProbeResult result;
    Microsoft::WRL::ComPtr<IStream> stream;
    result.create = ::CoCreateInstance(
        kClassId, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(stream.GetAddressOf()));
    if (FAILED(result.create)) return result;
    if (!stream) {
        result.create = E_UNEXPECTED;
        return result;
    }

    Reply reply;
    reply.signature = 0;
    ULONG bytes = 0;
    result.read = stream->Read(&reply, sizeof(reply), &bytes);
    if (SUCCEEDED(result.read)) {
        if (result.read != S_OK || bytes != sizeof(reply) ||
            reply.signature != kReplySignature || reply.pid == 0 ||
            (reply.integrity_rid != SECURITY_MANDATORY_LOW_RID &&
             reply.integrity_rid != SECURITY_MANDATORY_MEDIUM_RID) ||
            reply.elevated != FALSE) {
            result.read = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        } else {
            result.server = reply;
        }
    }
    return result;
}

inline std::wstring FormatResult(const ProbeResult& result) {
    auto text = std::format(L"create=0x{:08X}; read=0x{:08X}",
        std::bit_cast<uint32_t>(result.create), std::bit_cast<uint32_t>(result.read));
    if (result.read == S_OK) {
        text += std::format(L"\nserver_pid={}; integrity_rid={}; elevated={}",
            result.server.pid, result.server.integrity_rid, result.server.elevated != FALSE);
    }
    return text;
}

} // namespace qiqi::host::activation
