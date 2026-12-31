// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/config/cfgproto.h"

#include <filesystem>
#include <string_view>

namespace qiqi::broker {

class Runtime;

std::filesystem::path WritePullTestPhrasePath(std::wstring_view store_subkey);
std::filesystem::path WritePullTestUserDictionaryPath(std::wstring_view store_subkey);
HRESULT RelayWriteFrame(const std::wstring& store_subkey, std::span<const uint8_t> frame,
    std::span<uint8_t> response, size_t& received) noexcept;
HRESULT RequireWritePullWriter(std::wstring_view store_subkey, const Runtime& writer) noexcept;
HRESULT PullWriteRequest(std::wstring_view store_subkey, Runtime& writer) noexcept;

// The return status describes framing. A valid request frame receives its commit status in a receipt.
HRESULT ProcessWritePullFrame(std::span<const uint8_t> frame, Runtime& writer, std::vector<uint8_t>& response) noexcept;

} // namespace qiqi::broker
