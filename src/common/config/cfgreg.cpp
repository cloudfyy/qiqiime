// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config/cfgreg.h"

#include "common/log/logger.h"
#include "common/support/RAII.h"

#include <gsl/gsl>

#include <array>
#include <bit>
#include <limits>
#include <new>
#include <string>
#include <type_traits>
#include <utility>

namespace qiqi {
namespace {

constexpr const wchar_t*
    kCommitTraceValue =
        L"ConfigCommitTraceId";
constexpr const wchar_t*
    kCommitActivityValue =
        L"ConfigCommitActivityId";
constexpr const wchar_t*
    kCommitRevisionValue =
        L"ConfigCommitRevision";
constexpr const wchar_t* kConfigSequenceValue = L"ConfigSequence";

const wchar_t*
    g_config_reg_subkey_override =
        nullptr;

HRESULT WriteRegDwordResult(
    HKEY key,
    const wchar_t* name,
    DWORD value) noexcept {
    const LSTATUS error =
        ::RegSetValueExW(
            key,
            name,
            0,
            REG_DWORD,
            reinterpret_cast<
                const BYTE*>(&value),
            sizeof(value));
    if (error != ERROR_SUCCESS) {
        QIQI_LOG_ERROR(
            "WriteRegDword::"
            "RegSetValueExW failed "
            "(error={})",
            error);
    }
    return HRESULT_FROM_WIN32(error);
}

bool CheckRegistryRead(
    LSTATUS error,
    std::string_view operation) noexcept {
    if (error != ERROR_SUCCESS &&
        error != ERROR_FILE_NOT_FOUND) {
        QIQI_LOG_WARN(
            "{} failed (error={})",
            operation,
            error);
    }
    return error == ERROR_SUCCESS;
}

HRESULT ReadRegDwordResult(
    HKEY key,
    const wchar_t* name,
    DWORD& output) noexcept {
    DWORD type = 0;
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS error =
        ::RegQueryValueExW(
            key,
            name,
            nullptr,
            &type,
            reinterpret_cast<
                LPBYTE>(&value),
            &size);
    if (!CheckRegistryRead(
            error,
            "ReadRegDword::"
            "RegQueryValueExW")) {
        return HRESULT_FROM_WIN32(error);
    }
    if (type != REG_DWORD ||
        size != sizeof(value)) {
        QIQI_LOG_WARN(
            "ReadRegDword rejected an "
            "invalid type or size "
            "(hr=0x{:08X})",
            static_cast<unsigned long>(
                HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA)));
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    output = value;
    return S_OK;
}

HRESULT WriteRegGuidResult(
    HKEY key,
    const wchar_t* name,
    const GUID& value) noexcept {
    const auto bytes =
        std::bit_cast<
            std::array<
                BYTE,
                sizeof(GUID)>>(value);
    const LSTATUS error =
        ::RegSetValueExW(
            key,
            name,
            0,
            REG_BINARY,
            bytes.data(),
            gsl::narrow_cast<DWORD>(
                bytes.size()));
    if (error != ERROR_SUCCESS) {
        QIQI_LOG_ERROR(
            "WriteRegGuid::"
            "RegSetValueExW failed "
            "(error={})",
            error);
    }
    return HRESULT_FROM_WIN32(error);
}

HRESULT ReadRegGuidResult(
    HKEY key,
    const wchar_t* name,
    GUID& value) noexcept {
    std::array<BYTE, sizeof(GUID)>
        bytes{};
    DWORD type = 0;
    DWORD size =
        gsl::narrow_cast<DWORD>(
            bytes.size());
    const LSTATUS error =
        ::RegQueryValueExW(
            key,
            name,
            nullptr,
            &type,
            bytes.data(),
            &size);
    if (!CheckRegistryRead(
            error,
            "ReadRegGuid::"
            "RegQueryValueExW")) {
        return HRESULT_FROM_WIN32(error);
    }
    if (type != REG_BINARY ||
        size != bytes.size()) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    value = std::bit_cast<GUID>(bytes);
    return S_OK;
}

HRESULT WriteRegQwordResult(
    HKEY key,
    const wchar_t* name,
    uint64_t value) noexcept {
    const auto bytes =
        std::bit_cast<
            std::array<
                BYTE,
                sizeof(value)>>(value);
    const LSTATUS error =
        ::RegSetValueExW(
            key,
            name,
            0,
            REG_QWORD,
            bytes.data(),
            gsl::narrow_cast<DWORD>(
                bytes.size()));
    if (error != ERROR_SUCCESS) {
        QIQI_LOG_ERROR(
            "WriteRegQword::"
            "RegSetValueExW failed "
            "(error={})",
            error);
    }
    return HRESULT_FROM_WIN32(error);
}

HRESULT ReadRegQwordResult(
    HKEY key,
    const wchar_t* name,
    uint64_t& value) noexcept {
    std::array<BYTE, sizeof(value)>
        bytes{};
    DWORD type = 0;
    DWORD size =
        gsl::narrow_cast<DWORD>(
            bytes.size());
    const LSTATUS error =
        ::RegQueryValueExW(
            key,
            name,
            nullptr,
            &type,
            bytes.data(),
            &size);
    if (!CheckRegistryRead(
            error,
            "ReadRegQword::"
            "RegQueryValueExW")) {
        return HRESULT_FROM_WIN32(error);
    }
    if (type != REG_QWORD ||
        size != bytes.size()) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    value =
        std::bit_cast<uint64_t>(bytes);
    return S_OK;
}

bool ReadRegDword(
    HKEY key,
    const wchar_t* name,
    DWORD& output) noexcept {
    return SUCCEEDED(
        ReadRegDwordResult(
            key,
            name,
            output));
}

HRESULT WriteRegStringResult(
    HKEY key,
    const wchar_t* name,
    std::wstring_view value) noexcept {
    const DWORD size =
        gsl::narrow_cast<DWORD>(
            (value.size() + 1) *
            sizeof(wchar_t));
    const LSTATUS error =
        ::RegSetValueExW(
            key,
            name,
            0,
            REG_SZ,
            reinterpret_cast<
                const BYTE*>(
                    value.data()),
            size);
    if (error != ERROR_SUCCESS) {
        QIQI_LOG_ERROR(
            "WriteRegString::"
            "RegSetValueExW failed "
            "(error={})",
            error);
    }
    return HRESULT_FROM_WIN32(error);
}

HRESULT ReadRegStringResult(
    HKEY key,
    const wchar_t* name,
    std::wstring& output) {
    DWORD type = 0;
    DWORD size = 0;
    const LSTATUS size_error =
        ::RegQueryValueExW(
            key,
            name,
            nullptr,
            &type,
            nullptr,
            &size);
    if (!CheckRegistryRead(
            size_error,
            "ReadRegString::"
            "RegQueryValueExW(size)")) {
        return HRESULT_FROM_WIN32(
            size_error);
    }
    if (type != REG_SZ ||
        size < sizeof(wchar_t) ||
        size >
            kMaxConfigRegistryStringBytes ||
        size % sizeof(wchar_t) != 0) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    std::wstring buffer(
        size / sizeof(wchar_t),
        L'\0');
    const LSTATUS data_error =
        ::RegQueryValueExW(
            key,
            name,
            nullptr,
            &type,
            reinterpret_cast<
                LPBYTE>(buffer.data()),
            &size);
    if (!CheckRegistryRead(
            data_error,
            "ReadRegString::"
            "RegQueryValueExW(data)")) {
        return HRESULT_FROM_WIN32(
            data_error);
    }
    if (type != REG_SZ ||
        size % sizeof(wchar_t) != 0) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    buffer.resize(size / sizeof(wchar_t));
    while (!buffer.empty() &&
           buffer.back() == L'\0') {
        buffer.pop_back();
    }
    output = std::move(buffer);
    return S_OK;
}

bool ReadRegString(
    HKEY key,
    const wchar_t* name,
    std::wstring& output) {
    return SUCCEEDED(
        ReadRegStringResult(
            key,
            name,
            output));
}

ScopedRegKey OpenOrCreateConfigRegKey(
    const wchar_t* subkey,
    REGSAM access,
    HANDLE transaction = nullptr,
    LSTATUS* error_output =
        nullptr) noexcept {
    if (error_output) {
        *error_output =
            ERROR_INVALID_PARAMETER;
    }
    if (!subkey) {
        subkey =
            GetActiveConfigRegistrySubKey();
    }
    if (*subkey == L'\0') {
        return {};
    }
    ScopedRegKey key;
    if ((access &
         (KEY_SET_VALUE |
          KEY_CREATE_SUB_KEY)) != 0) {
        DWORD disposition = 0;
        const auto create_key =
            [&](REGSAM sam) noexcept
            -> LSTATUS {
                if (transaction &&
                    transaction !=
                        INVALID_HANDLE_VALUE) {
                    return ::RegCreateKeyTransactedW(
                        HKEY_CURRENT_USER,
                        subkey,
                        0,
                        nullptr,
                        REG_OPTION_NON_VOLATILE,
                        sam,
                        nullptr,
                        key.Put(),
                        &disposition,
                        transaction,
                        nullptr);
                }
                return ::RegCreateKeyExW(
                    HKEY_CURRENT_USER,
                    subkey,
                    0,
                    nullptr,
                    REG_OPTION_NON_VOLATILE,
                    sam,
                    nullptr,
                    key.Put(),
                    &disposition);
            };
        const LSTATUS error =
            create_key(access);
        if (error_output) {
            *error_output = error;
        }
        if (error != ERROR_SUCCESS) {
            QIQI_LOG_ERROR(
                "Config::RegCreateKey "
                "failed (error={})",
                error);
        }
    } else if (
        transaction &&
        transaction !=
            INVALID_HANDLE_VALUE) {
        const LSTATUS error =
            ::RegOpenKeyTransactedW(
                HKEY_CURRENT_USER,
                subkey,
                0,
                access,
                key.Put(),
                transaction,
                nullptr);
        if (error_output) {
            *error_output = error;
        }
        if (error != ERROR_SUCCESS &&
            error != ERROR_FILE_NOT_FOUND) {
            QIQI_LOG_WARN(
                "Config::"
                "RegOpenKeyTransactedW "
                "failed (error={})",
                error);
        }
    } else {
        const LSTATUS error =
            ::RegOpenKeyExW(
                HKEY_CURRENT_USER,
                subkey,
                0,
                access,
                key.Put());
        if (error_output) {
            *error_output = error;
        }
        if (error != ERROR_SUCCESS &&
            error != ERROR_FILE_NOT_FOUND) {
            QIQI_LOG_WARN(
                "Config::RegOpenKeyExW "
                "failed (error={})",
                error);
        }
    }
    return key;
}

HRESULT ReadConfigSequence(HKEY key, uint64_t& sequence) noexcept {
    uint64_t value = 0;
    const HRESULT result = ReadRegQwordResult(key, kConfigSequenceValue, value);
    if (result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) return result;
    if (!log::CheckHResult(result, "Read configuration revision")) return result;
    if (value == 0) {
        constexpr HRESULT invalid = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        std::ignore = log::CheckHResult(invalid, "Read configuration revision");
        return invalid;
    }
    sequence = value;
    return S_OK;
}

HRESULT BumpRegistrySequenceResult(HKEY key, uint64_t& sequence) noexcept {
    uint64_t current = 0;
    const HRESULT read = ReadConfigSequence(key, current);
    if (FAILED(read) && read != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) return read;
    if (current == (std::numeric_limits<uint64_t>::max)()) {
        constexpr HRESULT overflow = HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        std::ignore = log::CheckHResult(overflow, "Advance configuration revision");
        return overflow;
    }
    const uint64_t next = current + 1;
    const HRESULT result = WriteRegQwordResult(key, kConfigSequenceValue, next);
    if (SUCCEEDED(result)) sequence = next;
    return result;
}

HRESULT BumpRegistrySequenceResult(
    HKEY key) noexcept {
    uint64_t ignored = 0;
    return BumpRegistrySequenceResult(
        key,
        ignored);
}

HRESULT WriteCommitTraceResult(
    HKEY key,
    uint64_t revision,
    const GUID* trace_id,
    const GUID* activity_id) noexcept {
    if (!trace_id && !activity_id) {
        return S_OK;
    }
    if (!trace_id ||
        !activity_id ||
        *trace_id == GUID_NULL ||
        *activity_id == GUID_NULL) {
        return E_INVALIDARG;
    }
    HRESULT result =
        WriteRegGuidResult(
            key,
            kCommitTraceValue,
            *trace_id);
    if (FAILED(result)) {
        return result;
    }
    result =
        WriteRegGuidResult(
            key,
            kCommitActivityValue,
            *activity_id);
    if (FAILED(result)) {
        return result;
    }
    return WriteRegQwordResult(
        key,
        kCommitRevisionValue,
        revision);
}

std::wstring WideSkinId(
    ImeSkinId id) {
    const auto text =
        ImeSkinIdToString(id);
    return {
        text.begin(),
        text.end()};
}

} // namespace

void SetConfigRegistrySubKeyOverrideForTest(
    const wchar_t* subkey_or_null) noexcept {
    g_config_reg_subkey_override =
        subkey_or_null;
}

const wchar_t*
GetActiveConfigRegistrySubKey() noexcept {
    return g_config_reg_subkey_override
        ? g_config_reg_subkey_override
        : kDefaultConfigRegSubKey;
}

bool HasConfigRegistrySubKeyOverride()
    noexcept {
    return g_config_reg_subkey_override !=
           nullptr;
}

HRESULT OpenConfigRegistryKeyResult(
    HKEY* key,
    REGSAM access,
    const wchar_t* subkey,
    HANDLE transaction) noexcept {
    if (!key) {
        return E_POINTER;
    }
    *key = nullptr;
    LSTATUS error = ERROR_SUCCESS;
    auto opened =
        OpenOrCreateConfigRegKey(
            subkey,
            access,
            transaction,
            &error);
    if (!opened) {
        return HRESULT_FROM_WIN32(error);
    }
    *key = opened.Detach();
    return S_OK;
}

HRESULT WriteRegistryDwordResult(
    HKEY key,
    const wchar_t* name,
    DWORD value) noexcept {
    return WriteRegDwordResult(
        key,
        name,
        value);
}

HRESULT ReadRegistryDwordResult(
    HKEY key,
    const wchar_t* name,
    DWORD& value) noexcept {
    return ReadRegDwordResult(
        key,
        name,
        value);
}

HRESULT WriteRegistryStringResult(
    HKEY key,
    const wchar_t* name,
    std::wstring_view value) noexcept {
    return WriteRegStringResult(
        key,
        name,
        value);
}

HRESULT ReadRegistryStringResult(
    HKEY key,
    const wchar_t* name,
    std::wstring& value) {
    return ReadRegStringResult(
        key,
        name,
        value);
}

HRESULT
BumpConfigRegistrySequenceResult(
    HKEY key) noexcept {
    return BumpRegistrySequenceResult(key);
}

HRESULT
BumpConfigRegistrySequenceResult(
    HKEY key,
    uint64_t& revision) noexcept {
    return BumpRegistrySequenceResult(
        key,
        revision);
}

HRESULT
WriteConfigRegistryCommitTraceResult(
    HKEY key,
    uint64_t revision,
    const GUID* commit_trace_id,
    const GUID* commit_activity_id) noexcept {
    return WriteCommitTraceResult(
        key,
        revision,
        commit_trace_id,
        commit_activity_id);
}

HRESULT ReadRestrictedAppPersistence(bool& enabled, const wchar_t* subkey) noexcept {
    enabled = false;
    ScopedRegKey key;
    HRESULT result = OpenConfigRegistryKeyResult(key.Put(), KEY_QUERY_VALUE, subkey);
    if (result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || result == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) {
        return S_OK;
    }
    if (FAILED(result)) return result;
    DWORD value = 0;
    result = ReadRegistryDwordResult(key.Get(), kRestrictedAppPersistenceConfigField.registry_key, value);
    if (result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) return S_OK;
    if (FAILED(result)) return result;
    if (!IsValidRestrictedAppPersistenceValue(value)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    enabled = value != 0;
    return S_OK;
}

HRESULT RequireRestrictedAppPersistence(const wchar_t* subkey) noexcept {
    bool enabled = false;
    const HRESULT result = ReadRestrictedAppPersistence(enabled, subkey);
    return FAILED(result) ? result : enabled ? S_OK : kRestrictedAppPersistenceDisabled;
}

HRESULT RemoveLegacyLauncherRunRegistration(
    const LauncherLogonRegistration& registration,
    HANDLE transaction) noexcept {
    if (!registration.run_subkey || *registration.run_subkey == L'\0') return E_INVALIDARG;
    try {
        ScopedRegKey key;
        const LSTATUS opened =
            transaction
                ? ::RegOpenKeyTransactedW(
                    HKEY_CURRENT_USER,
                    registration.run_subkey,
                    0,
                    KEY_SET_VALUE,
                    key.Put(),
                    transaction,
                    nullptr)
                : ::RegOpenKeyExW(
                    HKEY_CURRENT_USER,
                    registration.run_subkey,
                    0,
                    KEY_SET_VALUE,
                    key.Put());
        if (opened ==
                ERROR_FILE_NOT_FOUND ||
            opened ==
                ERROR_PATH_NOT_FOUND) {
            return S_OK;
        }
        if (opened !=
            ERROR_SUCCESS) {
            return HRESULT_FROM_WIN32(
                opened);
        }
        const LSTATUS removed =
            ::RegDeleteValueW(
                key.Get(),
                kLauncherRunValue);
        return removed ==
                    ERROR_FILE_NOT_FOUND
            ? S_OK
            : HRESULT_FROM_WIN32(
                removed);
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (const std::length_error&) {
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    }
}

HRESULT SaveConfigToRegistryResult(
    const QiQiConfig& config,
    const wchar_t* subkey,
    const GUID* commit_trace_id,
    const GUID* commit_activity_id,
    const LauncherLogonRegistration* logon_registration,
    std::optional<uint64_t> expected_revision) noexcept {
    try {
        const detail::
            ScopedConfigRegistryWrite
            registry_write;
        ScopedKernelTransaction txn;
        if (!txn) {
            QIQI_LOG_ERROR(
                "Failed to create registry "
                "transaction (error={})",
                txn.Error());
            return HRESULT_FROM_WIN32(
                txn.Error());
        }
        LSTATUS open_error =
            ERROR_SUCCESS;
        ScopedRegKey key =
            OpenOrCreateConfigRegKey(
                subkey,
                KEY_READ | KEY_WRITE,
                txn.Get(),
                &open_error);
        if (!key) {
            QIQI_LOG_ERROR(
                "SaveConfigToRegistry::"
                "OpenOrCreateConfigRegKey "
                "failed (error={})",
                open_error);
            return HRESULT_FROM_WIN32(
                open_error);
        }
        if (expected_revision) {
            uint64_t current = 0;
            const HRESULT read = ReadConfigSequence(key.Get(), current);
            if (FAILED(read)) return read;
            if (current != *expected_revision) return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
        }
        HRESULT result = S_OK;
        ForEachConfigField(
            [&](const auto& field) {
                if (FAILED(result)) {
                    return;
                }
                using T =
                    std::remove_cvref_t<
                        decltype(
                            config.*
                            (field.member))>;
                if constexpr (
                    std::is_same_v<
                        T,
                        ImeSkinId>) {
                    const std::wstring id =
                        WideSkinId(
                            config.*
                            (field.member));
                    if (id.empty()) {
                        QIQI_LOG_ERROR(
                            "Saving an invalid "
                            "skin selection was "
                            "rejected "
                            "(hr=0x{:08X})",
                            static_cast<
                                unsigned long>(
                                    E_INVALIDARG));
                        result = E_INVALIDARG;
                    } else {
                        result =
                            WriteRegStringResult(
                                key.Get(),
                                field.registry_key,
                                id);
                    }
                } else {
                    result =
                        WriteRegDwordResult(
                            key.Get(),
                            field.registry_key,
                            gsl::narrow_cast<
                                DWORD>(
                                field.RegistryValue(
                                    config)));
                }
            });
        ForEachConfigStringField(
            [&](const auto& field) {
                if (FAILED(result)) {
                    return;
                }
                const std::wstring& value =
                    config.*(field.member);
                if (field.backup_key ==
                        "candidate_font_family" &&
                    !IsValidCandidateFontFamily(
                        value)) {
                    QIQI_LOG_ERROR(
                        "Saving an invalid "
                        "candidate font family "
                        "was rejected "
                        "(hr=0x{:08X})",
                        static_cast<
                            unsigned long>(
                                E_INVALIDARG));
                    result = E_INVALIDARG;
                } else {
                    result =
                        WriteRegStringResult(
                            key.Get(),
                            field.registry_key,
                            value);
                }
            });
        if (FAILED(result)) {
            return result;
        }
        result =
            WriteRegStringResult(
                key.Get(),
                L"PrimaryDictPath",
                config.primary_dict_path);
        if (FAILED(result)) {
            return result;
        }
        result =
            WriteRegStringResult(
                key.Get(),
                L"UserDictPath",
                config.user_dict_path);
        if (FAILED(result)) {
            return result;
        }
        uint64_t revision = 0;
        result =
            BumpRegistrySequenceResult(
                key.Get(),
                revision);
        if (FAILED(result)) {
            return result;
        }
        result =
            WriteCommitTraceResult(
                key.Get(),
                revision,
                commit_trace_id,
                commit_activity_id);
        if (FAILED(result)) {
            return result;
        }
        if (logon_registration) {
            result = RemoveLegacyLauncherRunRegistration(
                *logon_registration,
                txn.Get());
            if (!log::CheckHResult(
                    result,
                    "SaveConfigToRegistry::"
                    "RemoveLegacyLauncherRun")) {
                return result;
            }
        }
        key.Reset();
        if (!txn.Commit()) {
            QIQI_LOG_ERROR(
                "SaveConfigToRegistry::"
                "CommitTransaction failed "
                "(error={})",
                txn.Error());
            return HRESULT_FROM_WIN32(
                txn.Error());
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        QIQI_LOG_ERROR(
            "SaveConfigToRegistry "
            "allocation failed");
        return E_OUTOFMEMORY;
    } catch (...) {
        QIQI_LOG_ERROR(
            "SaveConfigToRegistry failed "
            "with a C++ exception");
        return E_FAIL;
    }
}

bool SaveConfigToRegistry(
    const QiQiConfig& config,
    const wchar_t* subkey) noexcept {
    return SUCCEEDED(
        SaveConfigToRegistryResult(
            config,
            subkey));
}

HRESULT LoadConfigCommitTraceFromRegistry(
    GUID& trace_id,
    GUID& activity_id,
    uint64_t& revision,
    const wchar_t* subkey) noexcept {
    trace_id = GUID_NULL;
    activity_id = GUID_NULL;
    revision = 0;
    LSTATUS open_error =
        ERROR_SUCCESS;
    const ScopedRegKey key =
        OpenOrCreateConfigRegKey(
            subkey,
            KEY_READ,
            nullptr,
            &open_error);
    if (!key) {
        return HRESULT_FROM_WIN32(
            open_error);
    }
    GUID loaded_trace = GUID_NULL;
    GUID loaded_activity = GUID_NULL;
    uint64_t loaded_revision = 0;
    HRESULT result =
        ReadRegGuidResult(
            key.Get(),
            kCommitTraceValue,
            loaded_trace);
    if (FAILED(result)) {
        return result;
    }
    result =
        ReadRegGuidResult(
            key.Get(),
            kCommitActivityValue,
            loaded_activity);
    if (FAILED(result)) {
        return result;
    }
    result =
        ReadRegQwordResult(
            key.Get(),
            kCommitRevisionValue,
            loaded_revision);
    if (FAILED(result)) {
        return result;
    }
    if (loaded_trace == GUID_NULL ||
        loaded_activity == GUID_NULL) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    trace_id = loaded_trace;
    activity_id = loaded_activity;
    revision = loaded_revision;
    return S_OK;
}

bool LoadConfigFromRegistry(
    QiQiConfig& output,
    uint64_t* sequence_output,
    const wchar_t* subkey) noexcept {
    try {
        const ScopedRegKey key =
            OpenOrCreateConfigRegKey(
                subkey,
                KEY_READ);
        if (!key) {
            return false;
        }
        uint64_t sequence = 0;
        if (FAILED(ReadConfigSequence(key.Get(), sequence))) {
            return false;
        }
        if (sequence_output) {
            *sequence_output = sequence;
        }

        QiQiConfig config{};
        DWORD value = 0;
        ForEachConfigField(
            [&](const auto& field) {
                using T =
                    std::remove_cvref_t<
                        decltype(
                            config.*
                            (field.member))>;
                if constexpr (
                    std::is_same_v<
                        T,
                        ImeSkinId>) {
                    std::wstring id;
                    const HRESULT read =
                        ReadRegStringResult(
                            key.Get(),
                            field.registry_key,
                            id);
                    if (SUCCEEDED(read)) {
                        config.*(
                            field.member) =
                            ParseImeSkinId(
                                std::wstring_view(
                                    id))
                                .value_or(
                                    ImeSkinId::
                                        Invalid);
                        if (config.*(
                                field.member) ==
                            ImeSkinId::Invalid) {
                            QIQI_LOG_WARN(
                                "Configured skin "
                                "ID is invalid "
                                "(hr=0x{:08X})",
                                static_cast<
                                    unsigned long>(
                                        HRESULT_FROM_WIN32(
                                            ERROR_INVALID_DATA)));
                        }
                    } else if (
                        read !=
                        HRESULT_FROM_WIN32(
                            ERROR_FILE_NOT_FOUND)) {
                        config.*(
                            field.member) =
                            ImeSkinId::
                                Invalid;
                        QIQI_LOG_WARN(
                            "Reading the skin "
                            "selection failed "
                            "(hr=0x{:08X})",
                            static_cast<
                                unsigned long>(
                                    read));
                    }
                } else if (
                    ReadRegDword(
                        key.Get(),
                        field.registry_key,
                        value) &&
                    !field.Assign(
                        config,
                        value)) {
                    QIQI_LOG_WARN(
                        "Configured scalar is "
                        "out of range "
                        "(field={}, "
                        "hr=0x{:08X})",
                        field.backup_key,
                        static_cast<
                            unsigned long>(
                                HRESULT_FROM_WIN32(
                                    ERROR_INVALID_DATA)));
                }
            });
        ForEachConfigStringField(
            [&](const auto& field) {
                std::wstring text;
                const HRESULT read =
                    ReadRegStringResult(
                        key.Get(),
                        field.registry_key,
                        text);
                if (SUCCEEDED(read)) {
                    if (field.backup_key !=
                            "candidate_font_family" ||
                        IsValidCandidateFontFamily(
                            text)) {
                        config.*(
                            field.member) =
                            std::move(text);
                    } else {
                        QIQI_LOG_WARN(
                            "Configured candidate "
                            "font family is "
                            "invalid "
                            "(hr=0x{:08X})",
                            static_cast<
                                unsigned long>(
                                    HRESULT_FROM_WIN32(
                                        ERROR_INVALID_DATA)));
                    }
                } else if (
                    read !=
                    HRESULT_FROM_WIN32(
                        ERROR_FILE_NOT_FOUND)) {
                    QIQI_LOG_WARN(
                        "Reading configuration "
                        "string failed "
                        "(field={}, "
                        "hr=0x{:08X})",
                        field.backup_key,
                        static_cast<
                            unsigned long>(
                                read));
                }
            });
        std::ignore =
            ReadRegString(
                key.Get(),
                L"PrimaryDictPath",
                config.primary_dict_path);
        std::ignore =
            ReadRegString(
                key.Get(),
                L"UserDictPath",
                config.user_dict_path);
        output = std::move(config);
        return true;
    } catch (...) {
        QIQI_LOG_ERROR(
            "LoadConfigFromRegistry failed "
            "with a C++ exception");
        return false;
    }
}

HRESULT ReadRegistryConfigSequence(uint64_t& sequence, const wchar_t* subkey) noexcept {
    ScopedRegKey key;
    const HRESULT result = OpenConfigRegistryKeyResult(key.Put(), KEY_QUERY_VALUE, subkey);
    return FAILED(result) ? result : ReadConfigSequence(key.Get(), sequence);
}

uint64_t QueryRegistryConfigSequence(const wchar_t* subkey) noexcept {
    uint64_t sequence = 0;
    std::ignore = ReadRegistryConfigSequence(sequence, subkey);
    return sequence;
}

HRESULT
LoadSharedDictionarySyncDirectoryFromRegistry(
    SharedDictionaryKind kind,
    std::filesystem::path& directory,
    const wchar_t* subkey) {
    if (!IsValidSharedDictionaryKind(
            kind)) {
        return E_INVALIDARG;
    }
    directory.clear();
    ScopedRegKey key;
    const HRESULT open_result =
        OpenConfigRegistryKeyResult(
            key.Put(),
            KEY_READ,
            subkey);
    std::wstring path;
    HRESULT result =
        SUCCEEDED(open_result)
            ? ReadRegistryStringResult(
                  key.Get(),
                  std::wstring(
                      SharedDictionarySyncDirectoryRegistryValue(
                          kind))
                      .c_str(),
                  path)
            : open_result;
    if (SUCCEEDED(result) &&
        !path.empty()) {
        directory =
            std::filesystem::path(path);
        if (!directory.is_absolute()) {
            directory.clear();
            result =
                HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA);
        }
    }
    std::ignore =
        log::CheckHResult(
            result,
            "LoadSharedDictionarySyncDirectory");
    return result;
}

HRESULT
LoadUserDictSyncDirectoryFromRegistry(
    std::filesystem::path& directory,
    const wchar_t* subkey) {
    return
        LoadSharedDictionarySyncDirectoryFromRegistry(
            SharedDictionaryKind::
                UserDictionary,
            directory,
            subkey);
}

} // namespace qiqi
