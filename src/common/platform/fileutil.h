// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "common/support/RAII.h"
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace qiqi {

// Shared UTF-16 buffer capacity including the terminator, not a universal path-length limit.
inline constexpr std::size_t kWin32PathBufferChars = 32'768;

// Convert wide string (UTF-16 on Windows) to UTF-8.
std::string WideToUtf8(std::wstring_view wide) noexcept;

// Convert UTF-8 string to Windows wide string (UTF-16).
std::wstring Utf8ToWide(std::string_view utf8) noexcept;

enum class Utf8ErrorPolicy { Reject, Replace };

// Leaves out_text unchanged on failure; Reject is for validated input, Replace preserves legacy decoding.
HRESULT Utf8ToWideResult(
    std::string_view utf8, std::wstring& out_text, Utf8ErrorPolicy policy = Utf8ErrorPolicy::Reject);

// Query the full filesystem path of a loaded module (exe or dll). Returns empty path on failure.
std::filesystem::path GetModuleFilePath(void* module_handle) noexcept;

// Shared by the native and WOW64 runtime; no search in the host's current directory.
HRESULT ResolveSharedRuntimeDataPath(std::wstring_view name, std::filesystem::path& output) noexcept;

// Return the current user's known Local AppData directory plus QiQiIME.
std::filesystem::path GetAppDataDirectory() noexcept;
HRESULT GetAppDataDirectoryResult(std::filesystem::path& output) noexcept;

namespace detail {
HRESULT ResolveKnownAppDataDirectory(HRESULT known_result, std::wstring_view known_path,
    std::filesystem::path& output) noexcept;
}

// Strip leading UTF-8 BOM (\xEF\xBB\xBF) if present.
constexpr std::string_view StripUtf8Bom(std::string_view sv) noexcept {
    if (sv.starts_with("\xEF\xBB\xBF")) {
        sv.remove_prefix(3);
    }
    return sv;
}

// Read an entire file into a std::string in one pass. Returns false if file cannot be opened.
bool ReadFileToUtf8String(const std::filesystem::path& file_path, std::string& out_content);
HRESULT ReadFileToUtf8StringResult(
    const std::filesystem::path& file_path, std::string& out_content,
    size_t max_bytes = 64 * 1024 * 1024);

// S_FALSE means missing. The verified leaf is held without delete sharing; ancestors are not verified.
HRESULT OpenDataItemNoReparse(const std::filesystem::path& path, bool directory, DWORD access,
    ScopedFileHandle& file) noexcept;
HRESULT RemoveFileNoReparse(const std::filesystem::path& path) noexcept;

// Holds a stable read-only view and keeps the disk file open against in-place writes.
class ReadOnlyFileMapping final {
public:
    HRESULT Open(const std::filesystem::path& path, size_t minimum_size, size_t maximum_size) noexcept;
    void Reset() noexcept;
    std::span<const uint8_t> Bytes() const noexcept {
        if (!view_) return {};
        return {static_cast<const uint8_t*>(view_.Get()), size_};
    }

private:
    ScopedFileHandle file_;
    ScopedMappedView view_;
    size_t size_ = 0;
};

// Write a byte buffer atomically to target_path via an exclusive-write temporary file + MoveFileExW,
// using ScopedFileHandle RAII and gsl::finally to guarantee temporary file cleanup on any error or exception.
bool WriteFileAtomically(const std::filesystem::path& target_path, std::span<const uint8_t> bytes);

// HRESULT-preserving form for callers that must distinguish failed writes.
HRESULT WriteFileAtomicallyResult(const std::filesystem::path& target_path, std::span<const uint8_t> bytes);

} // namespace qiqi
