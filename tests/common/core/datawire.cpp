// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/core/test.h"

#include "common/storage/datawire.h"
#include "common/support/dictcodec.h"
#include "common/support/wubicode.h"

#include <limits>
#include <span>
#include <string>
#include <vector>

namespace qiqi::test::common_cases {
namespace {

constexpr uint32_t
    kMutationHeaderBytes = 16;
constexpr size_t kMissingOffset =
    (std::numeric_limits<
        size_t>::max)();

struct RequestLayout {
    size_t entries_count =
        kMissingOffset;
    size_t first_entry =
        kMissingOffset;
    size_t first_entry_code =
        kMissingOffset;
    size_t first_word_count =
        kMissingOffset;
    size_t first_word_length =
        kMissingOffset;
    size_t metadata_size =
        kMissingOffset;
    size_t blob_size =
        kMissingOffset;
    size_t payload_end =
        kMissingOffset;
};

uint32_t ReadLe32At(
    std::span<const uint8_t> bytes,
    size_t offset) {
    QIQI_TEST_CHECK(
        offset + 4 <= bytes.size());
    uint32_t value = 0;
    for (size_t index = 0;
         index < 4;
         ++index) {
        value |=
            gsl::narrow_cast<uint32_t>(
                gsl::at(
                    bytes,
                    offset + index))
            << (index * 8);
    }
    return value;
}

void WriteLeNumber(
    std::span<uint8_t> bytes,
    size_t offset,
    uint64_t value,
    size_t byte_count) {
    QIQI_TEST_CHECK(
        offset + byte_count <=
        bytes.size());
    for (size_t index = 0;
         index < byte_count;
         ++index) {
        gsl::at(
            bytes,
            offset + index) =
            gsl::narrow_cast<uint8_t>(
                value & 0xFFu);
        value >>= 8;
    }
}

void Reseal(
    std::vector<uint8_t>& bytes) {
    QIQI_TEST_CHECK(
        bytes.size() >=
        codec::
            kFnv1a64ChecksumBytes);
    bytes.resize(
        bytes.size() -
        codec::
            kFnv1a64ChecksumBytes);
    codec::
        AppendFnv1a64Checksum(
            bytes);
}

void SkipWString(
    std::span<const uint8_t> bytes,
    size_t& cursor) {
    const uint32_t count =
        ReadLe32At(
            bytes, cursor);
    cursor += 4;
    QIQI_TEST_CHECK(
        cursor +
                gsl::narrow_cast<
                    size_t>(
                    count) *
                    2 <=
            bytes.size());
    cursor +=
        gsl::narrow_cast<size_t>(
            count) *
        2;
}

RequestLayout
LocateSingleRequest(
    std::span<const uint8_t> bytes) {
    QIQI_TEST_CHECK(
        bytes.size() >=
        kMutationHeaderBytes +
            codec::
                kFnv1a64ChecksumBytes);
    QIQI_TEST_CHECK(
        ReadLe32At(
            bytes, 8) == 1);
    RequestLayout layout;
    size_t cursor =
        kMutationHeaderBytes;
    cursor += 3 + 4 + 4;
    SkipWString(bytes, cursor);
    SkipWString(bytes, cursor);
    layout.entries_count = cursor;
    const uint32_t entries =
        ReadLe32At(
            bytes, cursor);
    cursor += 4;
    if (entries != 0) {
        layout.first_entry =
            cursor;
        layout.first_entry_code =
            cursor;
        cursor += 4;
        layout.first_word_count =
            cursor;
        const uint32_t word_count =
            ReadLe32At(
                bytes, cursor);
        cursor += 4;
        if (word_count != 0) {
            layout.first_word_length =
                cursor;
            for (uint32_t index = 0;
                 index < word_count;
                 ++index) {
                SkipWString(
                    bytes, cursor);
            }
        }
        for (uint32_t entry = 1;
             entry < entries;
             ++entry) {
            cursor += 4;
            const uint32_t words =
                ReadLe32At(
                    bytes, cursor);
            cursor += 4;
            for (uint32_t word = 0;
                 word < words;
                 ++word) {
                SkipWString(
                    bytes, cursor);
            }
        }
    }
    layout.metadata_size =
        cursor;
    const uint32_t metadata_size =
        ReadLe32At(
            bytes, cursor);
    cursor +=
        size_t{4} +
        gsl::narrow_cast<
            size_t>(
            metadata_size);
    layout.blob_size =
        cursor;
    const uint32_t blob_size =
        ReadLe32At(
            bytes, cursor);
    cursor +=
        size_t{4} +
        gsl::narrow_cast<
            size_t>(
            blob_size);
    QIQI_TEST_CHECK(
        cursor ==
        bytes.size() -
            codec::
                kFnv1a64ChecksumBytes);
    layout.payload_end = cursor;
    return layout;
}

bool SameMutation(
    const data::Mutation& left,
    const data::Mutation& right) {
    return left.kind == right.kind &&
        left.operation ==
            right.operation &&
        left.packed_code ==
            right.packed_code &&
        left.replacement_packed_code ==
            right
                .replacement_packed_code &&
        left.word == right.word &&
        left.replacement_word ==
            right.replacement_word &&
        left.entries ==
            right.entries &&
        left.metadata ==
            right.metadata &&
        left.bytes == right.bytes &&
        left.replace_existing ==
            right.replace_existing &&
        left.binary ==
            right.binary;
}

data::Mutation
MarkerMutation() {
    return data::Mutation{
        .kind =
            data::Kind::
                UserDictionary,
        .operation =
            data::Operation::Add,
        .packed_code =
            PackWubiCode(
                L"abcd"),
        .word = L"unchanged",
    };
}

void CheckRequestRoundTrip(
    const data::Mutation&
        mutation) {
    const data::Request request{
        .mutations = {mutation}};
    QIQI_TEST_CHECK(
        data::ValidateRequest(
            request) == S_OK);
    std::vector<uint8_t> bytes;
    QIQI_TEST_CHECK(
        data::EncodeRequest(
            request, bytes) == S_OK);
    data::Request decoded;
    QIQI_TEST_CHECK(
        data::DecodeRequest(
            bytes, decoded) == S_OK);
    QIQI_TEST_CHECK(
        decoded.mutations.size() ==
            1);
    QIQI_TEST_CHECK(
        SameMutation(
            decoded.mutations.front(),
            mutation));
}

void CheckRequestInvalid(
    data::Mutation mutation) {
    const data::Request request{
        .mutations = {
            std::move(mutation)}};
    QIQI_TEST_CHECK(
        data::ValidateRequest(
            request) ==
        E_INVALIDARG);
    std::vector<uint8_t> bytes{
        7, 8, 9};
    const auto unchanged = bytes;
    QIQI_TEST_CHECK(
        data::EncodeRequest(
            request, bytes) ==
        E_INVALIDARG);
    QIQI_TEST_CHECK(
        bytes == unchanged);
}

void CheckRequestFrameRejected(
    std::span<const uint8_t> bytes,
    HRESULT expected) {
    data::Request decoded{
        .mutations = {
            MarkerMutation()}};
    QIQI_TEST_CHECK(
        data::DecodeRequest(
            bytes, decoded) ==
        expected);
    QIQI_TEST_CHECK(
        decoded.mutations.size() ==
            1 &&
        decoded.mutations.front()
                .word ==
            L"unchanged");
}

void CheckResultFrameRejected(
    std::span<const uint8_t> bytes,
    HRESULT expected) {
    data::Result decoded;
    decoded
        .primary_dictionary_path =
        L"unchanged";
    decoded
        .phrase_frequency_sequence =
        17;
    decoded
        .phrase_frequency_baseline = {
        0x11111111,
        0x2222,
        0x3333,
        {4, 5, 6, 7,
         8, 9, 10, 11}};
    QIQI_TEST_CHECK(
        data::DecodeResult(
            bytes, decoded) ==
        expected);
    QIQI_TEST_CHECK(
        decoded
                .primary_dictionary_path ==
            L"unchanged" &&
        decoded
                .phrase_frequency_sequence ==
            17 &&
        decoded
                .phrase_frequency_baseline
                    .Data1 ==
            0x11111111);
}

} // namespace

void
TestDataTransportBoundaries() {
    const dict_import::WordMap
        entries{
            {PackWubiCode(L"abcd"),
             {L"词甲", L"词乙"}}};
    const auto add =
        data::Mutation{
            .kind =
                data::Kind::
                    UserDictionary,
            .operation =
                data::Operation::Add,
            .packed_code =
                PackWubiCode(
                    L"abcd"),
            .word = L"用户词",
        };
    const std::vector<
        data::Mutation>
        valid{
            add,
            {
                .kind =
                    data::Kind::
                        UserDictionary,
                .operation =
                    data::Operation::
                        Modify,
                .packed_code =
                    PackWubiCode(
                        L"abcd"),
                .replacement_packed_code =
                    PackWubiCode(
                        L"abce"),
                .word = L"旧词",
                .replacement_word =
                    L"新词",
            },
            {
                .kind =
                    data::Kind::
                        UserDictionary,
                .operation =
                    data::Operation::
                        Remove,
                .packed_code =
                    PackWubiCode(
                        L"abcd"),
                .word = L"移除词",
            },
            {
                .kind =
                    data::Kind::
                        UserDictionary,
                .operation =
                    data::Operation::
                        Import,
                .word = L"source.txt",
                .entries = entries,
            },
            {
                .kind =
                    data::Kind::
                        UserDictionary,
                .operation =
                    data::Operation::
                        RenameImportSource,
                .word = L"old-id",
                .replacement_word =
                    L"new-name",
            },
            {
                .kind =
                    data::Kind::
                        UserDictionary,
                .operation =
                    data::Operation::
                        ForgetImportSource,
                .word = L"old-id",
            },
            {
                .kind =
                    data::Kind::
                        UserDictionary,
                .operation =
                    data::Operation::
                        Restore,
                .entries = entries,
                .metadata =
                    std::string{"{}"},
                .replace_existing =
                    true,
            },
            {
                .kind =
                    data::Kind::
                        PhraseFrequency,
                .operation =
                    data::Operation::
                        Reorder,
                .packed_code =
                    PackWubiCode(
                        L"abcd"),
                .word = L"动态词",
            },
            {
                .kind =
                    data::Kind::
                        PhraseFrequency,
                .operation =
                    data::Operation::
                        Remove,
                .packed_code =
                    PackWubiCode(
                        L"abcd"),
                .word = L"动态词",
            },
            {
                .kind =
                    data::Kind::
                        PhraseFrequency,
                .operation =
                    data::Operation::
                        Clear,
            },
            {
                .kind =
                    data::Kind::
                        PhraseFrequency,
                .operation =
                    data::Operation::
                        Restore,
                .entries = entries,
                .replace_existing =
                    true,
            },
            {
                .kind =
                    data::Kind::
                        PrimaryDictionary,
                .operation =
                    data::Operation::
                        Publish,
            },
            {
                .kind =
                    data::Kind::
                        PrimaryDictionary,
                .operation =
                    data::Operation::
                        Restore,
                .bytes = {1, 2, 3},
            },
            {
                .kind =
                    data::Kind::
                        PrimaryDictionary,
                .operation =
                    data::Operation::
                        Restore,
                .bytes = {1, 2, 3},
                .binary = true,
            },
            {
                .kind = data::Kind::UserDictionary,
                .operation = data::Operation::RemoveImportSourceEntries,
                .word = L"source-id",
                .metadata = std::string(64, 'a'),
            },
        };
    for (const auto& mutation :
         valid) {
        CheckRequestRoundTrip(
            mutation);
    }
    auto source_removal = valid.back();
    source_removal.metadata.clear();
    CheckRequestInvalid(source_removal);
    source_removal.metadata = std::string(64, 'x');
    CheckRequestInvalid(source_removal);
    source_removal = valid.back();
    source_removal.kind = data::Kind::PhraseFrequency;
    CheckRequestInvalid(source_removal);
    source_removal = valid.back();
    source_removal.entries = entries;
    CheckRequestInvalid(source_removal);
    source_removal = valid.back();
    source_removal.word.clear();
    CheckRequestInvalid(source_removal);

    data::Request largest;
    largest.mutations.assign(
        data::
            kMaxBrokerDataMutations,
        gsl::at(valid, 7));
    QIQI_TEST_CHECK(
        data::ValidateRequest(
            largest) == S_OK);
    std::vector<uint8_t> bytes;
    QIQI_TEST_CHECK(
        data::EncodeRequest(
            largest, bytes) == S_OK);
    data::Request decoded;
    QIQI_TEST_CHECK(
        data::DecodeRequest(
            bytes, decoded) == S_OK);
    QIQI_TEST_CHECK(
        decoded.mutations.size() ==
        data::
            kMaxBrokerDataMutations);
    largest.mutations.push_back(
        gsl::at(valid, 7));
    QIQI_TEST_CHECK(
        FAILED(
            data::ValidateRequest(
                largest)));

    data::Request empty;
    QIQI_TEST_CHECK(
        FAILED(
            data::ValidateRequest(
                empty)));
    data::Request multiple_user{
        .mutations = {add, add}};
    QIQI_TEST_CHECK(
        FAILED(
            data::ValidateRequest(
                multiple_user)));
    data::Request mixed{
        .mutations = {
            gsl::at(valid, 7),
            add}};
    QIQI_TEST_CHECK(
        FAILED(
            data::ValidateRequest(
                mixed)));
    data::Request clear_batch{
        .mutations = {
            gsl::at(valid, 9),
            gsl::at(valid, 7)}};
    QIQI_TEST_CHECK(
        FAILED(
            data::ValidateRequest(
                clear_batch)));
    data::Request restore_batch{
        .mutations = {
            gsl::at(valid, 10),
            gsl::at(valid, 7)}};
    QIQI_TEST_CHECK(
        FAILED(
            data::ValidateRequest(
                restore_batch)));

    auto invalid = add;
    invalid.packed_code = 0;
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.word.clear();
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.word.assign(
        data::kMaxBrokerDataWordChars +
            1,
        L'x');
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid
        .replacement_packed_code =
        PackWubiCode(L"abce");
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.replacement_word =
        L"unexpected";
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.entries = entries;
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.metadata = "{}";
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.bytes = {1};
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.binary = true;
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.replace_existing =
        true;
    CheckRequestInvalid(invalid);

    invalid = gsl::at(valid, 3);
    invalid.entries.clear();
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 3);
    invalid.entries.emplace(
        0, std::vector<std::wstring>{
               L"bad"});
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 3);
    invalid.entries.at(
        PackWubiCode(L"abcd"))
        .clear();
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 3);
    invalid.entries.at(
        PackWubiCode(L"abcd"))
        .front()
        .clear();
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 3);
    invalid.entries.at(
        PackWubiCode(L"abcd"))
        .front()
        .assign(
            data::
                    kMaxBrokerDataWordChars +
                1,
            L'x');
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 3);
    invalid.entries.emplace(
        0x01000100,
        std::vector<std::wstring>{
            L"padding"});
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 3);
    invalid.entries.emplace(
        0x1B000000,
        std::vector<std::wstring>{
            L"range"});
    CheckRequestInvalid(invalid);

    invalid = gsl::at(valid, 1);
    invalid
        .replacement_packed_code =
        0;
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 4);
    invalid.replacement_word
        .clear();
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 5);
    invalid.replacement_word =
        L"unexpected";
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 6);
    invalid.binary = true;
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 6);
    invalid.bytes = {1};
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 10);
    invalid.metadata = "{}";
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 10);
    invalid.binary = true;
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 10);
    invalid.bytes = {1};
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 11);
    invalid.kind =
        data::Kind::
            UserDictionary;
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 12);
    invalid.bytes.clear();
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 12);
    invalid.replace_existing =
        true;
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 12);
    invalid.entries = entries;
    CheckRequestInvalid(invalid);
    invalid = gsl::at(valid, 12);
    invalid.metadata = "{}";
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.operation =
        static_cast<data::
                         Operation>(
            0);
    CheckRequestInvalid(invalid);
    invalid = add;
    invalid.kind =
        static_cast<data::Kind>(
            0);
    CheckRequestInvalid(invalid);

    data::Request single{
        .mutations = {add}};
    QIQI_TEST_CHECK(
        data::EncodeRequest(
            single, bytes) == S_OK);
    const auto valid_add_frame =
        bytes;
    CheckRequestFrameRejected(
        {}, HRESULT_FROM_WIN32(
               ERROR_INVALID_DATA));
    auto oversized =
        std::vector<uint8_t>(
            data::
                    kMaxBrokerDataRequestBytes +
                1);
    CheckRequestFrameRejected(
        oversized,
        HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA));
    oversized.resize(
        data::
            kMaxBrokerDataRequestBytes);
    data::Request over_limit_frame{
        .mutations = {
            gsl::at(valid, 12)}};
    over_limit_frame
        .mutations.front()
        .bytes =
        std::move(oversized);
    QIQI_TEST_CHECK(
        data::ValidateRequest(
            over_limit_frame) ==
        S_OK);
    std::vector<uint8_t>
        over_limit_output{
            1, 2, 3};
    const auto
        over_limit_unchanged =
            over_limit_output;
    QIQI_TEST_CHECK(
        data::EncodeRequest(
            over_limit_frame,
            over_limit_output) ==
        HRESULT_FROM_WIN32(
            ERROR_BUFFER_OVERFLOW));
    QIQI_TEST_CHECK(
        over_limit_output ==
        over_limit_unchanged);
    over_limit_frame = {};

    auto malformed =
        valid_add_frame;
    gsl::at(malformed, 19) ^= 1;
    CheckRequestFrameRejected(
        malformed,
        HRESULT_FROM_WIN32(
            ERROR_CRC));

    const auto reject_resealed =
        [&](
            std::vector<uint8_t>
                frame,
            HRESULT expected =
                HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA)) {
            Reseal(frame);
            CheckRequestFrameRejected(
                frame, expected);
        };
    malformed =
        valid_add_frame;
    WriteLeNumber(
        malformed, 0, 0, 4);
    reject_resealed(
        malformed,
        HRESULT_FROM_WIN32(
            ERROR_UNKNOWN_REVISION));
    malformed =
        valid_add_frame;
    WriteLeNumber(
        malformed, 4, 99, 4);
    reject_resealed(
        malformed,
        HRESULT_FROM_WIN32(
            ERROR_UNKNOWN_REVISION));
    malformed =
        valid_add_frame;
    WriteLeNumber(
        malformed, 8, 0, 4);
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    WriteLeNumber(
        malformed,
        8,
        data::
                kMaxBrokerDataMutations +
            1,
        4);
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    WriteLeNumber(
        malformed, 12, 1, 4);
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    gsl::at(malformed, 16) = 4;
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    gsl::at(malformed, 16) = 0;
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    gsl::at(malformed, 17) = 11;
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    gsl::at(malformed, 17) = 0;
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    gsl::at(malformed, 18) = 4;
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    WriteLeNumber(
        malformed, 19, 0, 4);
    reject_resealed(malformed);

    const auto add_layout =
        LocateSingleRequest(
            valid_add_frame);
    malformed =
        valid_add_frame;
    WriteLeNumber(
        malformed,
        add_layout
            .metadata_size,
        dict_import::
                kMaximumMetadataBytes +
            1,
        4);
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    WriteLeNumber(
        malformed,
        add_layout.blob_size,
        data::
                kMaxBrokerDataRequestBytes +
            1,
        4);
    reject_resealed(malformed);
    malformed =
        valid_add_frame;
    malformed.insert(
        malformed.begin() +
            add_layout.payload_end,
        1);
    reject_resealed(malformed);
    for (size_t length = 0;
         length <
         valid_add_frame.size();
         ++length) {
        malformed.assign(
            valid_add_frame.begin(),
            valid_add_frame.begin() +
                length);
        if (malformed.size() >=
            codec::
                kFnv1a64ChecksumBytes) {
            Reseal(malformed);
        }
        CheckRequestFrameRejected(
            malformed,
            HRESULT_FROM_WIN32(
                ERROR_INVALID_DATA));
    }

    data::Request import_request{
        .mutations = {
            gsl::at(valid, 3)}};
    QIQI_TEST_CHECK(
        data::EncodeRequest(
            import_request,
            bytes) == S_OK);
    const auto valid_import_frame =
        bytes;
    const auto import_layout =
        LocateSingleRequest(
            valid_import_frame);
    QIQI_TEST_CHECK(
        import_layout
                .first_entry_code !=
            kMissingOffset &&
        import_layout
                .first_word_count !=
            kMissingOffset &&
        import_layout
                .first_word_length !=
            kMissingOffset);
    malformed =
        valid_import_frame;
    WriteLeNumber(
        malformed,
        import_layout
            .entries_count,
        1'000'001,
        4);
    reject_resealed(malformed);
    malformed =
        valid_import_frame;
    WriteLeNumber(
        malformed,
        import_layout
            .first_entry_code,
        0,
        4);
    reject_resealed(malformed);
    malformed =
        valid_import_frame;
    WriteLeNumber(
        malformed,
        import_layout
            .first_word_count,
        0,
        4);
    reject_resealed(malformed);
    malformed =
        valid_import_frame;
    WriteLeNumber(
        malformed,
        import_layout
            .first_word_count,
        1'000'001,
        4);
    reject_resealed(malformed);
    malformed =
        valid_import_frame;
    WriteLeNumber(
        malformed,
        import_layout
            .first_word_length,
        0,
        4);
    reject_resealed(malformed);
    malformed =
        valid_import_frame;
    WriteLeNumber(
        malformed,
        import_layout
            .first_word_length,
        data::
                kMaxBrokerDataWordChars +
            1,
        4);
    reject_resealed(malformed);

    malformed =
        valid_import_frame;
    const auto entry_begin =
        malformed.begin() +
        import_layout.first_entry;
    const auto entry_end =
        malformed.begin() +
        import_layout.metadata_size;
    const std::vector<uint8_t>
        duplicate_entry(
            entry_begin,
            entry_end);
    malformed.insert(
        malformed.begin() +
            import_layout.metadata_size,
        duplicate_entry.begin(),
        duplicate_entry.end());
    WriteLeNumber(
        malformed,
        import_layout
            .entries_count,
        2,
        4);
    reject_resealed(malformed);

    malformed =
        valid_import_frame;
    malformed.erase(
        malformed.begin() +
            import_layout.first_entry,
        malformed.begin() +
            import_layout.metadata_size);
    WriteLeNumber(
        malformed,
        import_layout
            .entries_count,
        0,
        4);
    reject_resealed(malformed);

    data::Result result;
    result.import_summary = {
        .added = 3,
        .associated = 4,
        .blocked = 1,
        .invalid_lines = 2,
        .reused_source = true,
        .effects_possible = true,
    };
    result
        .phrase_frequency_baseline = {
        0x10203040,
        0x5060,
        0x7080,
        {0x90, 0xA0,
         0xB0, 0xC0,
         0xD0, 0xE0,
         0xF0, 0x01}};
    result
        .phrase_frequency_sequence =
        9;
    result
        .primary_dictionary_path =
        L"C:\\QiQiIME\\primary.qdict";
    QIQI_TEST_CHECK(
        data::EncodeResult(
            result, bytes) == S_OK);
    const auto valid_result_frame =
        bytes;
    data::Result result_decoded;
    QIQI_TEST_CHECK(
        data::DecodeResult(
            bytes, result_decoded) ==
        S_OK);
    QIQI_TEST_CHECK(
        result_decoded.import_summary
                .added ==
            result.import_summary.added &&
        result_decoded.import_summary
                .associated ==
            result.import_summary
                .associated &&
        result_decoded.import_summary
                .blocked ==
            result.import_summary
                .blocked &&
        result_decoded.import_summary
                .invalid_lines ==
            result.import_summary
                .invalid_lines &&
        result_decoded.import_summary
                .reused_source &&
        result_decoded.import_summary
                .effects_possible &&
        result_decoded
                .phrase_frequency_baseline ==
            result
                .phrase_frequency_baseline &&
        result_decoded
                .phrase_frequency_sequence ==
            result
                .phrase_frequency_sequence &&
        result_decoded
                .primary_dictionary_path ==
            result
                .primary_dictionary_path);

    const auto invalid_result =
        [&](
            data::Result value) {
            std::vector<uint8_t>
                output{4, 5, 6};
            const auto unchanged =
                output;
            QIQI_TEST_CHECK(
                data::EncodeResult(
                    value, output) ==
                HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA));
            QIQI_TEST_CHECK(
                output == unchanged);
        };
    auto bad_result = result;
    bad_result
        .phrase_frequency_sequence =
        0;
    invalid_result(bad_result);
    bad_result = data::Result{};
    bad_result
        .phrase_frequency_sequence =
        1;
    invalid_result(bad_result);
    bad_result = data::Result{};
    bad_result
        .primary_dictionary_path
        .assign(
            data::
                    kMaxBrokerDataWordChars +
                1,
            L'x');
    invalid_result(bad_result);

    CheckResultFrameRejected(
        {},
        HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA));
    oversized.resize(
        data::
                kMaxBrokerDataResultBytes +
            1);
    CheckResultFrameRejected(
        oversized,
        HRESULT_FROM_WIN32(
            ERROR_INVALID_DATA));
    malformed =
        valid_result_frame;
    gsl::at(malformed, 8) ^= 1;
    CheckResultFrameRejected(
        malformed,
        HRESULT_FROM_WIN32(
            ERROR_CRC));

    const auto reject_result =
        [&](
            std::vector<uint8_t>
                frame,
            HRESULT expected =
                HRESULT_FROM_WIN32(
                    ERROR_INVALID_DATA)) {
            Reseal(frame);
            CheckResultFrameRejected(
                frame, expected);
        };
    malformed =
        valid_result_frame;
    WriteLeNumber(
        malformed, 0, 0, 4);
    reject_result(
        malformed,
        HRESULT_FROM_WIN32(
            ERROR_UNKNOWN_REVISION));
    malformed =
        valid_result_frame;
    WriteLeNumber(
        malformed, 4, 99, 4);
    reject_result(
        malformed,
        HRESULT_FROM_WIN32(
            ERROR_UNKNOWN_REVISION));
    malformed =
        valid_result_frame;
    gsl::at(malformed, 40) = 2;
    reject_result(malformed);
    malformed =
        valid_result_frame;
    gsl::at(malformed, 41) = 2;
    reject_result(malformed);
    malformed =
        valid_result_frame;
    WriteLeNumber(
        malformed, 66,
        data::
                kMaxBrokerDataWordChars +
            1,
        4);
    reject_result(malformed);
    malformed =
        valid_result_frame;
    WriteLeNumber(
        malformed, 58, 0, 8);
    reject_result(malformed);
    malformed =
        valid_result_frame;
    malformed.insert(
        malformed.end() -
            codec::
                kFnv1a64ChecksumBytes,
        1);
    reject_result(malformed);
    for (size_t length = 0;
         length <
         valid_result_frame.size();
         ++length) {
        malformed.assign(
            valid_result_frame.begin(),
            valid_result_frame.begin() +
                length);
        if (malformed.size() >=
            codec::
                kFnv1a64ChecksumBytes) {
            Reseal(malformed);
        }
        CheckResultFrameRejected(
            malformed,
            HRESULT_FROM_WIN32(
                ERROR_INVALID_DATA));
    }

    if constexpr (
        sizeof(size_t) == 4) {
        malformed =
            valid_result_frame;
        WriteLeNumber(
            malformed,
            8,
            (std::numeric_limits<
                uint64_t>::max)(),
            8);
        reject_result(
            malformed,
            HRESULT_FROM_WIN32(
                ERROR_ARITHMETIC_OVERFLOW));
    }

    data::Result default_result;
    QIQI_TEST_CHECK(
        data::EncodeResult(
            default_result,
            bytes) == S_OK);
    QIQI_TEST_CHECK(
        data::DecodeResult(
            bytes,
            result_decoded) == S_OK);
    QIQI_TEST_CHECK(
        result_decoded
            .primary_dictionary_path
            .empty() &&
        result_decoded
                .phrase_frequency_baseline ==
            GUID_NULL &&
        result_decoded
                .phrase_frequency_sequence ==
            0);
}

} // namespace qiqi::test::common_cases
