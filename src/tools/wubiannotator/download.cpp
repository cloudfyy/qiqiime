// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tools/wubiannotator/download.h"
#include "common/platform/fileutil.h"

#include <array>
#include <format>

namespace qiqi::wubi_annotation {

HRESULT OutlineDownload::Read(std::wstring_view character, std::stop_token stop, std::string& output) {
    constexpr HRESULT cancelled = HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if (stop.stop_requested()) return cancelled;
    if (!host_) {
        Connection session(::WinHttpOpen(L"QiQiIME Wubi Annotator", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
        if (!session) return LastErrorToHResult();
        if (!::WinHttpSetTimeouts(session.Get(), 5000, 5000, 5000, 10000)) return LastErrorToHResult();
        Connection host(::WinHttpConnect(session.Get(), L"raw.githubusercontent.com", INTERNET_DEFAULT_HTTPS_PORT, 0));
        if (!host) return LastErrorToHResult();
        session_ = std::move(session);
        host_ = std::move(host);
    }

    std::wstring path = std::format(L"/chanind/hanzi-writer-data/{}/data/", kOutlineRevision);
    for (const unsigned char byte : WideToUtf8(character)) path.append(std::format(L"%{:02X}", byte));
    path.append(L".json");
    Connection request(::WinHttpOpenRequest(host_.Get(), L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE));
    if (!request) return LastErrorToHResult();
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!::WinHttpSetOption(request.Get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled))) {
        return LastErrorToHResult();
    }
    if (!::WinHttpSendRequest(request.Get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !::WinHttpReceiveResponse(request.Get(), nullptr)) {
        return LastErrorToHResult();
    }
    DWORD status = 0, status_size = sizeof(status);
    if (!::WinHttpQueryHeaders(request.Get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX)) {
        return LastErrorToHResult();
    }
    if (status != HTTP_STATUS_OK) return MAKE_HRESULT(SEVERITY_ERROR, FACILITY_HTTP, status);
    std::string bytes;
    std::array<char, 4096> buffer{};
    while (!stop.stop_requested()) {
        DWORD received = 0;
        if (!::WinHttpReadData(request.Get(), buffer.data(), static_cast<DWORD>(buffer.size()), &received)) {
            return LastErrorToHResult();
        }
        if (received == 0) {
            output = std::move(bytes);
            return S_OK;
        }
        if (received > kMaxGlyphBytes - bytes.size()) return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        bytes.append(buffer.data(), received);
    }
    return cancelled;
}

} // namespace qiqi::wubi_annotation
