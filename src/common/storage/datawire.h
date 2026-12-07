// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/log/trace.h"
#include "common/storage/dictimports.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace qiqi::data {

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
};

struct Result {
    dict_import::ImportSummary import_summary;
    GUID phrase_frequency_baseline = GUID_NULL;
    uint64_t phrase_frequency_sequence = 0;
    std::wstring primary_dictionary_path;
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

HRESULT CanApply(
    bool& available) noexcept;
using ApplyOverrideForTest =
    HRESULT (*)(
        const Request&,
        Result&) noexcept;
void SetApplyOverrideForTest(
    ApplyOverrideForTest override) noexcept;
bool HasApplyOverrideForTest() noexcept;
HRESULT Apply(
    const Request& request,
    Result& result,
    const trace::Context& trace) noexcept;
HRESULT Apply(
    std::span<const Mutation> mutations,
    Result& result,
    const trace::Context& trace) noexcept;
HRESULT Apply(
    const Request& request,
    const trace::Context& trace) noexcept;
HRESULT Apply(
    std::span<const Mutation> mutations,
    const trace::Context& trace) noexcept;

} // namespace qiqi::data
