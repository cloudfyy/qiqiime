// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/sharedsnapshot.h"

#include "common/config.h"
#include "common/fileutil.h"
#include "common/guids.h"
#include "common/logger.h"

#include <gsl/gsl>
#include <limits>
#include <utility>

namespace qiqi::shared_snapshot {
namespace {

constexpr size_t kMaxSnapshotBytes = 128u * 1024u * 1024u;

std::filesystem::path SnapshotName(Kind kind) {
    return kind == Kind::SystemPrimaryDictionary ? L"snapshot.qdict" : L"snapshot.txt";
}

} // namespace

std::filesystem::path DefaultDirectory(Kind kind) {
    const auto root = GetAppDataDirectory();
    if (root.empty()) return {};
    return root / (kind == Kind::SystemPrimaryDictionary ? L"primary_dict.qdict.sync" : L"user_dict.txt.sync");
}

std::filesystem::path SnapshotPath(Kind kind, const std::filesystem::path& directory) {
    return directory.empty() ? std::filesystem::path{} : directory / SnapshotName(kind);
}

sync::Source Source(Kind kind) noexcept {
    return {sync::DataType::Dictionary,
        kind == Kind::SystemPrimaryDictionary ? kGuidSyncSourcePrimaryDictionary : kGuidSyncSourceDictionary};
}

HRESULT SaveDirectoryToRegistry(
    Kind kind, const std::filesystem::path& directory, const wchar_t* subkey,
    const GUID* commit_trace_id, const GUID* broker_activity_id, bool* changed) {
    return SaveSharedDictionarySyncDirectoryToRegistry(
        kind, directory, subkey, commit_trace_id, broker_activity_id, changed);
}

HRESULT LoadDirectoryFromRegistry(
    Kind kind, std::filesystem::path& directory, const wchar_t* subkey) {
    return LoadSharedDictionarySyncDirectoryFromRegistry(kind, directory, subkey);
}

HRESULT PublishDirectory(
    Kind kind, const std::filesystem::path& directory, const wchar_t* subkey,
    bool wait_for_completion) noexcept {
    try {
        return wait_for_completion
            ? SaveSharedDictionarySyncDirectoryAndWait(
                kind, directory, subkey)
            : SaveSharedDictionarySyncDirectory(
                kind, directory, subkey);
    } catch (const std::bad_alloc&) {
        std::ignore = log::CheckHResult(E_OUTOFMEMORY, "Publish shared dictionary directory");
        return E_OUTOFMEMORY;
    } catch (...) {
        std::ignore = log::CheckHResult(E_UNEXPECTED, "Publish shared dictionary directory");
        return E_UNEXPECTED;
    }
}

HRESULT ReadSnapshot(
    Kind kind, const std::filesystem::path& directory, std::vector<uint8_t>& bytes) noexcept {
    try {
        if (directory.empty() || !directory.is_absolute()) return E_INVALIDARG;
        const ScopedFileHandle file(::CreateFileW(
            SnapshotPath(kind, directory).c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN |
                SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS,
            nullptr));
        if (!file) return HRESULT_FROM_WIN32(::GetLastError());
        if (::GetFileType(file.Get()) != FILE_TYPE_DISK) return E_INVALIDARG;
        LARGE_INTEGER size{};
        if (!::GetFileSizeEx(file.Get(), &size)) {
            return HRESULT_FROM_WIN32(::GetLastError());
        }
        if (size.QuadPart < 0 || std::cmp_greater(
                size.QuadPart, kMaxSnapshotBytes)) {
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        }
        std::vector<uint8_t> loaded(
            gsl::narrow_cast<size_t>(size.QuadPart));
        if (!loaded.empty()) {
            DWORD read = 0;
            if (!::ReadFile(
                    file.Get(),
                    loaded.data(),
                    gsl::narrow_cast<DWORD>(loaded.size()),
                    &read,
                    nullptr)) {
                return HRESULT_FROM_WIN32(::GetLastError());
            }
            if (read != loaded.size()) {
                return HRESULT_FROM_WIN32(ERROR_HANDLE_EOF);
            }
        }
        bytes = std::move(loaded);
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_UNEXPECTED;
    }
}

HRESULT PublishBytes(
    Kind kind, const std::filesystem::path& directory, std::span<const uint8_t> bytes,
    sync::Version& version) noexcept {
    try {
        if (directory.empty() || !directory.is_absolute() ||
            (bytes.empty() && kind == Kind::SystemPrimaryDictionary)) return E_INVALIDARG;
        if (bytes.size() > kMaxSnapshotBytes) {
            return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
        }
        std::error_code ec;
        if (directory.has_parent_path()) {
            std::filesystem::create_directories(directory.parent_path(), ec);
            if (ec) return HRESULT_FROM_WIN32(ec.value());
        }
        const auto source = Source(kind);
        const HRESULT created = sync::Channel::Create(directory, source);
        if (FAILED(created)) return created;
        const sync::Channel channel(directory, source);
        sync::Batch current;
        const sync::Version expected = version;
        const HRESULT read = channel.Read(expected, current);
        if (FAILED(read)) return read;
        version = current.version;
        const HRESULT hr = channel.Publish(
            current.version, sync::Operation::Add, {},
            [&]() -> HRESULT {
                const HRESULT written = WriteFileAtomicallyResult(
                    SnapshotPath(kind, directory), bytes);
                if (FAILED(written)) return written;
                return S_OK;
            }, version);
        return hr;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_UNEXPECTED;
    }
}

} // namespace qiqi::shared_snapshot
