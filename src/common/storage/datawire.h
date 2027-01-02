// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/log/trace.h"
#include "common/storage/dictimports.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace qiqi::data {

inline constexpr HRESULT kUserDictionarySelectionChanged = HRESULT_FROM_WIN32(ERROR_FILE_INVALID);

inline constexpr size_t
    kMaxBrokerDataRequestBytes =
    32u * 1024u * 1024u;
inline constexpr size_t
    kMaxBrokerDataResultBytes =
    128u * 1024u;
inline constexpr size_t
    kMaxBrokerDataMutations = 256;
inline constexpr size_t
    kMaxBrokerDataWordChars =
    16u * 1024u;

enum class Kind : uint8_t {
    UserDictionary = 1,
    PhraseFrequency = 2,
    PrimaryDictionary = 3,
};

enum class Operation : uint8_t {
    Add = 1,
    Modify = 2,
    Remove = 3,
    Reorder = 4,
    Clear = 5,
    Publish = 6,
    Import = 7,
    RenameImportSource = 8,
    ForgetImportSource = 9,
    Restore = 10,
    RemoveImportSourceEntries = 11,
};

struct Mutation {
    Kind kind = Kind::UserDictionary;
    Operation operation = Operation::Add;
    uint32_t packed_code = 0;
    uint32_t replacement_packed_code = 0;
    std::wstring word;
    std::wstring replacement_word;
    dict_import::WordMap entries;
    std::string metadata;
    std::vector<uint8_t> bytes;
    bool replace_existing = false;
    bool binary = false;
};

struct Request {
    std::vector<Mutation> mutations;
    // An empty selection means the default user dictionary; absence does not authorize a write.
    std::optional<std::wstring> user_dictionary_selection;
    std::optional<uint64_t> expected_config_revision;
};

struct Result {
    dict_import::ImportSummary import_summary;
    GUID phrase_frequency_baseline = GUID_NULL;
    uint64_t phrase_frequency_sequence = 0;
    std::wstring primary_dictionary_path;
    // The desktop Broker returns this in the trace result, not the data frame.
    uint64_t config_revision = 0;
};

HRESULT ValidateRequest(
    const Request& request) noexcept;
HRESULT EncodeRequest(
    const Request& request,
    std::vector<uint8_t>& bytes) noexcept;
HRESULT DecodeRequest(
    std::span<const uint8_t> bytes,
    Request& request) noexcept;
HRESULT EncodeResult(
    const Result& result,
    std::vector<uint8_t>& bytes) noexcept;
HRESULT DecodeResult(
    std::span<const uint8_t> bytes,
    Result& result) noexcept;

using MutationWriter = HRESULT (*)(
    const Request&, Result&, const trace::Context&) noexcept;

} // namespace qiqi::data
