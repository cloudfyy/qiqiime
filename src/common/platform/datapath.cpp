// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/platform/datapath.h"

#include "common/platform/fileutil.h"
#include "common/log/logger.h"

#include <filesystem>
#include <new>
#include <string_view>
#include <system_error>

namespace qiqi {
namespace {

HRESULT ResolveDefaultUserFilePath(std::wstring_view file_name, std::filesystem::path& output) noexcept {
    output.clear();
    std::filesystem::path directory;
    const HRESULT result = GetAppDataDirectoryResult(directory);
    if (FAILED(result)) return result;
    try {
        output = directory / file_name;
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    } catch (const std::filesystem::filesystem_error& error) {
        return SystemErrorToHResult(error);
    }
}

} // namespace

std::filesystem::path
GetDefaultUserDictPath() noexcept {
    std::filesystem::path output;
    std::ignore = log::CheckHResult(GetDefaultUserDictPathResult(output), "Resolve default user dictionary");
    return output;
}

std::filesystem::path
GetDefaultPhraseFreqPath() noexcept {
    std::filesystem::path output;
    std::ignore = log::CheckHResult(GetDefaultPhraseFreqPathResult(output), "Resolve default phrase frequency");
    return output;
}

HRESULT GetDefaultUserDictPathResult(std::filesystem::path& output) noexcept {
    return ResolveDefaultUserFilePath(L"user_dict.txt", output);
}

HRESULT GetDefaultPhraseFreqPathResult(std::filesystem::path& output) noexcept {
    return ResolveDefaultUserFilePath(L"phrase_freq.qfreq", output);
}

std::filesystem::path
GetManagedRestoredPrimaryPath(
    const std::filesystem::path&
        user_dict_path,
    bool binary) {
    auto parent =
        user_dict_path.parent_path();
    if (parent.empty()) {
        const auto default_path = GetDefaultUserDictPath();
        if (default_path.empty()) return {};
        parent = default_path.parent_path();
    }
    auto path =
        parent /
        L"qiqiime-restored-primary";
    path.replace_extension(
        binary ? L".qdict"
               : L".txt");
    return path;
}

std::filesystem::path
GetSyncChannelDirectoryForFile(
    const std::filesystem::path&
        file_path) {
    if (file_path.empty()) {
        return {};
    }
    std::error_code error;
    std::filesystem::path absolute =
        std::filesystem::absolute(
            file_path,
            error);
    if (error || absolute.empty()) {
        absolute = file_path;
    }
    return std::filesystem::path(
        absolute.wstring() + L".sync");
}

std::filesystem::path ResolveBundledDataFile(
    const std::filesystem::path&
        dll_directory,
    std::wstring_view file_name) {
    if (dll_directory.empty() ||
        file_name.empty()) {
        return std::filesystem::path(
            file_name);
    }
    std::error_code error;
    const std::filesystem::path direct =
        dll_directory / file_name;
    if (std::filesystem::exists(
            direct,
            error)) {
        return direct;
    }
    if (dll_directory.has_parent_path()) {
        const std::filesystem::path
            parent =
                dll_directory.parent_path();
        const std::filesystem::path
            shared_data =
                parent / L"data" /
                file_name;
        if (std::filesystem::exists(
                shared_data,
                error)) {
            return shared_data;
        }
        const std::filesystem::path
            shared_parent =
                parent / file_name;
        if (std::filesystem::exists(
                shared_parent,
                error)) {
            return shared_parent;
        }
    }
    return direct;
}

std::filesystem::path
ResolveConfiguredDictionaryPath(
    const std::filesystem::path&
        module_directory,
    std::wstring_view configured_path) {
    if (configured_path.empty()) {
        return {};
    }
    std::filesystem::path resolved(
        configured_path);
    if (resolved.is_relative() &&
        !module_directory.empty()) {
        resolved =
            ResolveBundledDataFile(
                module_directory,
                configured_path);
    }
    return resolved;
}

} // namespace qiqi
