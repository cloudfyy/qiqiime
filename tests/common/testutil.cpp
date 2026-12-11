// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/testutil.h"

#include <windows.h>
#include <bcrypt.h>
#include <gsl/gsl>

#include <array>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace qiqi::test {
namespace {

std::atomic<uint64_t> temporary_sequence =
    0;

[[noreturn]] void
ThrowFileError(
    std::string_view prefix,
    const std::filesystem::path& path) {
    throw std::runtime_error(
        std::string(prefix) +
        path.string());
}

std::string
HexStatus(NTSTATUS status) {
    std::ostringstream output;
    output
        << "0x"
        << std::hex
        << std::setw(8)
        << std::setfill('0')
        << gsl::narrow_cast<
               unsigned long>(status);
    return output.str();
}

} // namespace

ScopedTemporaryDirectory::
    ScopedTemporaryDirectory(
        std::string_view stem)
    : path_(
          std::filesystem::
                  temp_directory_path() /
          (std::string(stem) + "_" +
           std::to_string(
               ::GetCurrentProcessId()) +
           "_" +
           std::to_string(
               ::GetTickCount64()) +
           "_" +
           std::to_string(
               temporary_sequence
                   .fetch_add(1)))) {
    std::error_code error;
    std::filesystem::create_directories(
        path_, error);
    if (error) {
        throw std::runtime_error(
            "Could not create temporary directory " +
            path_.string() +
            ": " +
            error.message());
    }
}

ScopedTemporaryDirectory::
    ~ScopedTemporaryDirectory() noexcept {
    try {
        std::error_code error;
        std::ignore =
            std::filesystem::remove_all(
                path_, error);
        if (error) {
            std::fprintf(
                stderr,
                "[WARN] Could not remove temporary directory %ls (error=%d)\n",
                path_.c_str(),
                error.value());
        }
    } catch (...) {
        std::fputs(
            "[WARN] Temporary-directory cleanup threw\n",
            stderr);
    }
}

const std::filesystem::path&
ScopedTemporaryDirectory::Path()
    const noexcept {
    return path_;
}

std::vector<uint8_t>
ReadFileBytes(
    const std::filesystem::path& path) {
    std::ifstream input(
        path, std::ios::binary);
    if (!input) {
        ThrowFileError(
            "Could not open ", path);
    }
    input.seekg(0, std::ios::end);
    const auto length =
        input.tellg();
    if (length < 0 ||
        gsl::narrow_cast<uint64_t>(
            length) >
            (std::numeric_limits<ULONG>::
                 max)()) {
        throw std::runtime_error(
            "File is too large to read " +
            path.string());
    }
    input.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(
        gsl::narrow_cast<size_t>(
            length));
    if (!bytes.empty() &&
        !input.read(
            reinterpret_cast<char*>(
                bytes.data()),
            gsl::narrow_cast<
                std::streamsize>(
                bytes.size()))) {
        ThrowFileError(
            "Could not read ", path);
    }
    return bytes;
}

std::string
Sha256File(
    const std::filesystem::path& path) {
    auto bytes =
        ReadFileBytes(path);
    std::array<UCHAR, 32> digest{};
    const auto status =
        ::BCryptHash(
            BCRYPT_SHA256_ALG_HANDLE,
            nullptr,
            0,
            bytes.data(),
            gsl::narrow_cast<ULONG>(
                bytes.size()),
            digest.data(),
            gsl::narrow_cast<ULONG>(
                digest.size()));
    if (!BCRYPT_SUCCESS(status)) {
        throw std::runtime_error(
            "BCrypt SHA-256 failed for " +
            path.string() +
            ": " +
            HexStatus(status));
    }
    constexpr std::array<char, 16>
        digits{
            '0', '1', '2', '3',
            '4', '5', '6', '7',
            '8', '9', 'a', 'b',
            'c', 'd', 'e', 'f',
        };
    std::string encoded;
    encoded.reserve(
        digest.size() * 2);
    for (const uint8_t byte :
         digest) {
        encoded.push_back(
            gsl::at(
                digits,
                byte >> 4));
        encoded.push_back(
            gsl::at(
                digits,
                byte & 15));
    }
    return encoded;
}

} // namespace qiqi::test
