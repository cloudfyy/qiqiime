// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/storage/datawire.h"

#include "common/support/dictcodec.h"
#include "common/support/wubicode.h"
#include "common/log/logger.h"

#include <gsl/gsl>
#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace qiqi::data {
namespace {

constexpr uint32_t kMagic =
    0x41544151u; // QATA
constexpr uint32_t kVersion = 2;
constexpr size_t kHeaderBytes = 16;
constexpr uint32_t kHasUserDictionarySelection = 1;
constexpr uint32_t kHasExpectedConfigRevision = 2;
constexpr size_t kMaxUserDictionarySelectionChars = 32'767;
constexpr size_t kResultMinimumPayloadBytes =
    8 + 32 + 2 + 16 + 8 + 4;
constexpr uint32_t kResultMagic =
    0x52544151u;
constexpr size_t kMaximumWordMapEntries =
    1'000'000;
constexpr size_t kMaximumWordsPerEntry =
    1'000'000;

template <typename Operation>
HRESULT Checked(
    std::string_view operation,
    Operation&& invoke) noexcept {
    HRESULT result = E_UNEXPECTED;
    try {
        return invoke();
    } catch (const std::bad_alloc&) {
        result = E_OUTOFMEMORY;
    } catch (
        const std::length_error&) {
        result =
            HRESULT_FROM_WIN32(
                ERROR_ARITHMETIC_OVERFLOW);
    } catch (...) {
        result = E_UNEXPECTED;
    }
    std::ignore =
        log::CheckHResult(
            result, operation);
    return result;
}

bool ValidWordMap(
    const dict_import::WordMap&
        entries) noexcept {
    if (entries.size() >
        kMaximumWordMapEntries) {
        return false;
    }
    return std::ranges::all_of(
        entries,
        [](const auto& entry) {
            const auto& [packed, words] =
                entry;
            return IsValidPackedWubiCode(
                       packed) &&
                !words.empty() &&
                words.size() <=
                    kMaximumWordsPerEntry &&
                std::ranges::all_of(
                    words,
                    [](const std::wstring&
                           word) {
                        return !word.empty() &&
                            word.size() <=
                                kMaxBrokerDataWordChars;
                    });
        });
}

void AppendWordMap(
    std::vector<uint8_t>& output,
    const dict_import::WordMap&
        entries) {
    codec::AppendLe32(
        output,
        gsl::narrow_cast<uint32_t>(
            entries.size()));
    for (const auto& [code, words] :
         entries) {
        codec::AppendLe32(
            output, code);
        codec::AppendLe32(
            output,
            gsl::narrow_cast<uint32_t>(
                words.size()));
        for (const auto& word : words) {
            codec::AppendWString(
                output, word);
        }
    }
}

HRESULT ReadWordMap(
    codec::BinarySpanReader& reader,
    dict_import::WordMap& output) {
    const uint32_t code_count =
        reader.ReadLe32();
    if (!reader.Valid() ||
        code_count >
            kMaximumWordMapEntries) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    dict_import::WordMap entries;
    for (uint32_t index = 0;
         index < code_count;
         ++index) {
        const uint32_t packed =
            reader.ReadLe32();
        const uint32_t word_count =
            reader.ReadLe32();
        if (!IsValidPackedWubiCode(
                packed) ||
            word_count == 0 ||
            word_count >
                kMaximumWordsPerEntry) {
            return HRESULT_FROM_WIN32(
                ERROR_INVALID_DATA);
        }
        const auto [position,
                    inserted] =
            entries.try_emplace(
                packed);
        if (!inserted) {
            return HRESULT_FROM_WIN32(
                ERROR_INVALID_DATA);
        }
        auto& words =
            position->second;
        words.reserve(word_count);
        for (uint32_t word_index = 0;
             word_index < word_count;
             ++word_index) {
            auto word =
                reader.ReadWString(
                    kMaxBrokerDataWordChars);
            if (!reader.Valid() ||
                word.empty()) {
                return HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA);
            }
            words.push_back(
                std::move(word));
        }
    }
    output = std::move(entries);
    return reader.Valid()
        ? S_OK
        : HRESULT_FROM_WIN32(
              ERROR_INVALID_DATA);
}

bool ValidMutation(
    const Mutation& mutation) noexcept {
    const bool has_entries =
        !mutation.entries.empty();
    const bool has_metadata =
        !mutation.metadata.empty();
    const bool has_bytes =
        !mutation.bytes.empty();
    if (has_entries &&
        !ValidWordMap(
            mutation.entries)) {
        return false;
    }
    if (mutation.bytes.size() >
        kMaxBrokerDataRequestBytes) {
        return false;
    }
    if (mutation.operation !=
            Operation::Restore &&
        (mutation.replace_existing ||
         mutation.binary ||
         has_bytes)) {
        return false;
    }
    switch (mutation.operation) {
    case Operation::Add:
    case Operation::Remove:
    case Operation::Reorder:
        if (!IsValidPackedWubiCode(
                mutation.packed_code) ||
            mutation.word.empty() ||
            mutation.word.size() >
                kMaxBrokerDataWordChars) {
            return false;
        }
        if (mutation.replacement_packed_code != 0 ||
            !mutation.replacement_word.empty() ||
            has_entries ||
            has_metadata) {
            return false;
        }
        break;
    case Operation::Modify:
        if (!IsValidPackedWubiCode(
                mutation.packed_code) ||
            !IsValidPackedWubiCode(
                mutation.replacement_packed_code) ||
            mutation.word.empty() ||
            mutation.replacement_word.empty() ||
            mutation.word.size() >
                kMaxBrokerDataWordChars ||
            mutation.replacement_word
                    .size() >
                kMaxBrokerDataWordChars ||
            has_entries ||
            has_metadata) {
            return false;
        }
        break;
    case Operation::Clear:
    case Operation::Publish:
        if (mutation.packed_code != 0 ||
            mutation.replacement_packed_code != 0 ||
            !mutation.word.empty() ||
            !mutation.replacement_word.empty() ||
            has_entries ||
            has_metadata) {
            return false;
        }
        break;
    case Operation::Import:
        if (mutation.packed_code != 0 ||
            mutation.replacement_packed_code != 0 ||
            mutation.word.empty() ||
            mutation.word.size() >
                kMaxBrokerDataWordChars ||
            !mutation.replacement_word.empty() ||
            !has_entries ||
            has_metadata) {
            return false;
        }
        break;
    case Operation::RenameImportSource:
        if (mutation.packed_code != 0 ||
            mutation.replacement_packed_code != 0 ||
            mutation.word.empty() ||
            mutation.replacement_word.empty() ||
            mutation.word.size() >
                kMaxBrokerDataWordChars ||
            mutation.replacement_word.size() >
                kMaxBrokerDataWordChars ||
            has_entries ||
            has_metadata) {
            return false;
        }
        break;
    case Operation::ForgetImportSource:
        if (mutation.packed_code != 0 ||
            mutation.replacement_packed_code != 0 ||
            mutation.word.empty() ||
            mutation.word.size() >
                kMaxBrokerDataWordChars ||
            !mutation.replacement_word.empty() ||
            has_entries ||
            has_metadata) {
            return false;
        }
        break;
    case Operation::RemoveImportSourceEntries:
        if (mutation.kind != Kind::UserDictionary ||
            mutation.packed_code != 0 ||
            mutation.replacement_packed_code != 0 ||
            !dict_import::ValidName(mutation.word) ||
            !mutation.replacement_word.empty() ||
            has_entries || !dict_import::IsFingerprint(mutation.metadata)) {
            return false;
        }
        break;
    case Operation::Restore:
        if (mutation.packed_code != 0 ||
            mutation.replacement_packed_code != 0 ||
            !mutation.word.empty() ||
            !mutation.replacement_word.empty() ||
            mutation.metadata.size() >
                dict_import::kMaximumMetadataBytes) {
            return false;
        }
        break;
    }

    switch (mutation.kind) {
    case Kind::UserDictionary:
        return mutation.operation ==
                   Operation::Add ||
            mutation.operation ==
                Operation::Modify ||
            mutation.operation ==
                Operation::Remove ||
            mutation.operation ==
                Operation::Import ||
            mutation.operation ==
                Operation::RenameImportSource ||
            mutation.operation ==
                Operation::ForgetImportSource ||
            mutation.operation ==
                Operation::RemoveImportSourceEntries ||
            mutation.operation ==
                Operation::Restore &&
            !mutation.binary &&
            !has_bytes;
    case Kind::PhraseFrequency:
        return mutation.operation ==
                   Operation::Reorder ||
            mutation.operation ==
                Operation::Remove ||
            mutation.operation ==
                Operation::Clear ||
            mutation.operation ==
                Operation::Restore &&
            !mutation.binary &&
            !has_metadata &&
            !has_bytes;
    case Kind::PrimaryDictionary:
        return mutation.operation ==
                   Operation::Publish ||
            mutation.operation ==
                Operation::Restore &&
            has_bytes &&
            !mutation
                .replace_existing &&
            !has_entries &&
            !has_metadata;
    }
    return false;
}

bool ValidResult(
    const Result& result) noexcept {
    return result
                   .primary_dictionary_path
                   .size() <=
               kMaxBrokerDataWordChars &&
        (result
                 .phrase_frequency_baseline ==
             GUID_NULL) ==
            (result
                 .phrase_frequency_sequence ==
             0);
}

HRESULT CheckAndEncode(
    const Request& request,
    std::vector<uint8_t>& output) {
    const HRESULT valid =
        ValidateRequest(request);
    if (FAILED(valid)) {
        return valid;
    }
    std::vector<uint8_t> bytes;
    codec::AppendLe32(bytes, kMagic);
    codec::AppendLe32(bytes, kVersion);
    codec::AppendLe32(
        bytes,
        gsl::narrow_cast<uint32_t>(
            request.mutations.size()));
    codec::AppendLe32(bytes,
        (request.user_dictionary_selection ? kHasUserDictionarySelection : 0u) |
        (request.expected_config_revision ? kHasExpectedConfigRevision : 0u));
    if (request.user_dictionary_selection) {
        codec::AppendWString(bytes, *request.user_dictionary_selection);
    }
    if (request.expected_config_revision) codec::AppendLe64(bytes, *request.expected_config_revision);
    for (const auto& mutation :
         request.mutations) {
        bytes.push_back(
            std::to_underlying(
                mutation.kind));
        bytes.push_back(
            std::to_underlying(
                mutation.operation));
        bytes.push_back(
            static_cast<uint8_t>(
                (mutation
                     .replace_existing
                     ? 1
                     : 0) |
                (mutation.binary
                     ? 2
                     : 0)));
        codec::AppendLe32(
            bytes,
            mutation.packed_code);
        codec::AppendLe32(
            bytes,
            mutation.replacement_packed_code);
        codec::AppendWString(
            bytes,
            mutation.word);
        codec::AppendWString(
            bytes,
            mutation.replacement_word);
        AppendWordMap(
            bytes,
            mutation.entries);
        codec::AppendLe32(
            bytes,
            gsl::narrow_cast<uint32_t>(
                mutation.metadata.size()));
        bytes.insert(
            bytes.end(),
            mutation.metadata.begin(),
            mutation.metadata.end());
        codec::AppendLe32(
            bytes,
            gsl::narrow_cast<uint32_t>(
                mutation.bytes.size()));
        bytes.insert(
            bytes.end(),
            mutation.bytes.begin(),
            mutation.bytes.end());
        if (bytes.size() >
            kMaxBrokerDataRequestBytes -
                codec::
                    kFnv1a64ChecksumBytes) {
            return HRESULT_FROM_WIN32(
                ERROR_BUFFER_OVERFLOW);
        }
    }
    codec::AppendFnv1a64Checksum(
        bytes);
    output = std::move(bytes);
    return S_OK;
}

} // namespace

HRESULT ValidateRequest(
    const Request& request) noexcept {
    return Checked(
        "Data transport request validation",
        [&]() {
            if (request.mutations.empty() ||
                request.mutations.size() >
                    kMaxBrokerDataMutations ||
                !std::ranges::all_of(
                    request.mutations,
                    ValidMutation)) {
                return E_INVALIDARG;
            }
            const Kind kind =
                request.mutations.front().kind;
            if (request.expected_config_revision == 0) return E_INVALIDARG;
            if (request.user_dictionary_selection &&
                (kind != Kind::UserDictionary ||
                 request.user_dictionary_selection->size() > kMaxUserDictionarySelectionChars ||
                 request.user_dictionary_selection->find(L'\0') != std::wstring::npos)) {
                return E_INVALIDARG;
            }
            if (std::ranges::any_of(
                    request.mutations,
                    [kind](
                        const Mutation&
                            mutation) {
                        return mutation.kind !=
                            kind;
                    })) {
                return E_INVALIDARG;
            }
            if (kind !=
                Kind::PhraseFrequency &&
                request.mutations.size() !=
                    1) {
                return E_INVALIDARG;
            }
            if (kind ==
                    Kind::PhraseFrequency &&
                std::ranges::any_of(
                    request.mutations,
                    [](const Mutation&
                           mutation) {
                        return mutation.operation ==
                                   Operation::Clear ||
                               mutation.operation ==
                                   Operation::Restore;
                    }) &&
                request.mutations.size() !=
                    1) {
                return E_INVALIDARG;
            }
            return S_OK;
        });
}

HRESULT EncodeRequest(
    const Request& request,
    std::vector<uint8_t>& bytes) noexcept {
    return Checked(
        "Data transport request encode",
        [&]() {
            return CheckAndEncode(
                request, bytes);
        });
}

HRESULT DecodeRequest(
    std::span<const uint8_t> bytes,
    Request& request) noexcept {
    return Checked(
        "Data transport request decode",
        [&]() {
            std::span<const uint8_t>
                payload;
            const HRESULT checked =
                codec::
                    ValidateFnv1a64Checksum(
                        bytes,
                        kHeaderBytes,
                        kMaxBrokerDataRequestBytes,
                        payload);
            if (FAILED(checked)) {
                return checked;
            }
            codec::BinarySpanReader
                reader(payload);
            if (reader.ReadLe32() !=
                    kMagic ||
                reader.ReadLe32() !=
                    kVersion) {
                return HRESULT_FROM_WIN32(
                    ERROR_UNKNOWN_REVISION);
            }
            const uint32_t count =
                reader.ReadLe32();
            const uint32_t request_flags = reader.ReadLe32();
            if ((request_flags & ~(kHasUserDictionarySelection | kHasExpectedConfigRevision)) != 0 ||
                count == 0 ||
                count >
                    kMaxBrokerDataMutations) {
                return HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA);
            }
            Request decoded;
            if ((request_flags & kHasUserDictionarySelection) != 0) {
                decoded.user_dictionary_selection = reader.ReadWString(kMaxUserDictionarySelectionChars);
                if (!reader.Valid()) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            }
            if ((request_flags & kHasExpectedConfigRevision) != 0) {
                decoded.expected_config_revision = reader.ReadLe64();
                if (!reader.Valid()) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            }
            decoded.mutations.reserve(
                count);
            for (uint32_t index = 0;
                 index < count;
                 ++index) {
                Mutation mutation;
                const auto kind =
                    reader.ReadLeNumber(1);
                const auto operation =
                    reader.ReadLeNumber(1);
                if (kind >
                        std::to_underlying(
                            Kind::
                                PrimaryDictionary) ||
                    operation >
                        std::to_underlying(
                            Operation::
                                RemoveImportSourceEntries)) {
                    return HRESULT_FROM_WIN32(
                        ERROR_INVALID_DATA);
                }
                mutation.kind =
                    static_cast<Kind>(
                        kind);
                mutation.operation =
                    static_cast<Operation>(
                        operation);
                const auto flags =
                    reader.ReadLeNumber(1);
                if (flags > 3) {
                    return HRESULT_FROM_WIN32(
                        ERROR_INVALID_DATA);
                }
                mutation.replace_existing =
                    (flags & 1) != 0;
                mutation.binary =
                    (flags & 2) != 0;
                mutation.packed_code =
                    reader.ReadLe32();
                mutation
                    .replacement_packed_code =
                    reader.ReadLe32();
                mutation.word =
                    reader.ReadWString(
                        kMaxBrokerDataWordChars);
                mutation.replacement_word =
                    reader.ReadWString(
                        kMaxBrokerDataWordChars);
                const HRESULT result =
                    ReadWordMap(
                        reader,
                        mutation.entries);
                if (FAILED(result)) {
                    return result;
                }
                const uint32_t metadata_size =
                    reader.ReadLe32();
                if (!reader.Valid() ||
                    metadata_size >
                        dict_import::
                            kMaximumMetadataBytes) {
                    return HRESULT_FROM_WIN32(
                        ERROR_INVALID_DATA);
                }
                const auto metadata =
                    reader.ReadBytes(
                        metadata_size);
                mutation.metadata.assign(
                    metadata.begin(),
                    metadata.end());
                const uint32_t blob_size =
                    reader.ReadLe32();
                if (!reader.Valid() ||
                    blob_size >
                        kMaxBrokerDataRequestBytes) {
                    return HRESULT_FROM_WIN32(
                        ERROR_INVALID_DATA);
                }
                const auto blob =
                    reader.ReadBytes(
                        blob_size);
                mutation.bytes.assign(
                    blob.begin(),
                    blob.end());
                if (!reader.Valid() ||
                    !ValidMutation(
                        mutation)) {
                    return HRESULT_FROM_WIN32(
                        ERROR_INVALID_DATA);
                }
                decoded.mutations
                    .push_back(
                        std::move(mutation));
            }
            if (!reader.Empty()) {
                return HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA);
            }
            const HRESULT valid =
                ValidateRequest(decoded);
            if (FAILED(valid)) {
                return valid;
            }
            request = std::move(decoded);
            return S_OK;
        });
}

HRESULT EncodeResult(
    const Result& result,
    std::vector<uint8_t>& bytes) noexcept {
    return Checked(
        "Data transport result encode",
        [&]() {
            if (!ValidResult(result)) {
                return HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA);
            }
            std::vector<uint8_t> output;
            codec::AppendLe32(
                output, kResultMagic);
            codec::AppendLe32(
                output, kVersion);
            codec::AppendLe64(
                output,
                result.import_summary.added);
            codec::AppendLe64(
                output,
                result.import_summary.associated);
            codec::AppendLe64(
                output,
                result.import_summary.blocked);
            codec::AppendLe64(
                output,
                result.import_summary.invalid_lines);
            output.push_back(
                result.import_summary.reused_source
                    ? 1
                    : 0);
            output.push_back(
                result.import_summary.effects_possible
                    ? 1
                    : 0);
            codec::AppendGuid(
                output,
                result
                    .phrase_frequency_baseline);
            codec::AppendLe64(
                output,
                result
                    .phrase_frequency_sequence);
            codec::AppendWString(
                output,
                result
                    .primary_dictionary_path);
            codec::
                AppendFnv1a64Checksum(
                    output);
            bytes = std::move(output);
            return S_OK;
        });
}

namespace {

HRESULT DecodeResultChecked(
    std::span<const uint8_t> bytes,
    Result& result) {
    std::span<const uint8_t> payload;
    const HRESULT checked =
        codec::
            ValidateFnv1a64Checksum(
                bytes,
                kResultMinimumPayloadBytes,
                kMaxBrokerDataResultBytes,
                payload);
    if (FAILED(checked)) {
        return checked;
    }
    codec::BinarySpanReader
        reader(payload);
    if (reader.ReadLe32() !=
            kResultMagic ||
        reader.ReadLe32() !=
            kVersion) {
        return HRESULT_FROM_WIN32(
            ERROR_UNKNOWN_REVISION);
    }
    Result decoded;
    const auto read_count =
        [&](size_t& output) {
            const uint64_t value =
                reader.ReadLe64();
            if (value >
                (std::numeric_limits<
                    size_t>::max)()) {
                return false;
            }
            output =
                gsl::narrow_cast<size_t>(
                    value);
            return true;
        };
    if (!read_count(
            decoded.import_summary
                .added) ||
        !read_count(
            decoded.import_summary
                .associated) ||
        !read_count(
            decoded.import_summary
                .blocked) ||
        !read_count(
            decoded.import_summary
                .invalid_lines)) {
        return HRESULT_FROM_WIN32(
            ERROR_ARITHMETIC_OVERFLOW);
    }
    const auto reused =
        reader.ReadLeNumber(1);
    const auto effects =
        reader.ReadLeNumber(1);
    if (reused > 1 ||
        effects > 1) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    decoded.import_summary.reused_source =
        reused != 0;
    decoded.import_summary.effects_possible =
        effects != 0;
    decoded
        .phrase_frequency_baseline =
        reader.ReadGuid();
    decoded
        .phrase_frequency_sequence =
        reader.ReadLe64();
    decoded.primary_dictionary_path =
        reader.ReadWString(
            kMaxBrokerDataWordChars);
    if (!reader.Valid() ||
        !reader.Empty()) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    if (!ValidResult(decoded)) {
        return HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA);
    }
    result = decoded;
    return S_OK;
}

} // namespace

HRESULT DecodeResult(
    std::span<const uint8_t> bytes,
    Result& result) noexcept {
    return Checked(
        "Data transport result decode",
        [&]() {
            return DecodeResultChecked(
                bytes, result);
        });
}

} // namespace qiqi::data
