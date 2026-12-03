// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/config/cfgtypes.h"
#include "common/platform/fileutil.h"
#include "ime/engine/builtindict.h"
#include "ime/engine/candidatequery.h"
#include "ime/engine/conversion.h"
#include "ime/engine/dictruntime.h"

#include <bcrypt.h>
#include <gsl/gsl>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>
#include <windows.h>

namespace {

using Json = nlohmann::ordered_json;

constexpr unsigned int kBaselineFormat = 1;
constexpr unsigned int kGeneratorVersion = 1;
constexpr size_t kMaximumReportedDifferences = 20;
constexpr std::array<std::string_view, 4> kRuntimeDataFiles{
    "wubi86_jidian.txt",
    "wubi86_jidian_extra.txt",
    "wubi86_haifeng.txt",
    "conv.idx",
};

[[noreturn]] void Fail(std::string message) {
    throw std::runtime_error(std::move(message));
}

void Require(bool condition, std::string_view message) {
    if (!condition) {
        Fail(std::string(message));
    }
}

std::string Hex(uint64_t value) {
    std::ostringstream output;
    output << std::hex << std::setw(16)
           << std::setfill('0') << value;
    return output.str();
}

std::string
HResultText(HRESULT value) {
    std::ostringstream output;
    output << "0x" << std::hex
           << std::setw(8)
           << std::setfill('0')
           << gsl::narrow_cast<
                  unsigned long>(
                  value);
    return output.str();
}

class ScopedDirectory final {
public:
    explicit ScopedDirectory(
        std::filesystem::path path)
        : path_(std::move(path)) {
        std::filesystem::create_directories(path_);
    }

    ~ScopedDirectory() noexcept {
        try {
            std::error_code error;
            std::ignore =
                std::filesystem::remove_all(
                    path_, error);
            if (error) {
                std::cerr
                    << "[WARN] Could not remove replay temporary directory "
                    << path_ << ": "
                    << error.message()
                    << '\n';
            }
        } catch (...) {
            std::cerr
                << "[WARN] Candidate replay temporary-directory cleanup threw\n";
        }
    }

    ScopedDirectory(
        const ScopedDirectory&) = delete;
    ScopedDirectory& operator=(
        const ScopedDirectory&) = delete;

    const std::filesystem::path&
    Path() const noexcept {
        return path_;
    }

private:
    std::filesystem::path path_;
};

std::filesystem::path
MakeUniqueTemporaryDirectory(
    std::string_view stem) {
    const auto suffix =
        std::to_string(
            ::GetCurrentProcessId()) +
        "_" +
        std::to_string(
            ::GetTickCount64());
    return std::filesystem::temp_directory_path() /
        (std::string(stem) + "_" + suffix);
}

std::vector<uint8_t>
ReadBytes(const std::filesystem::path& path) {
    std::ifstream input(
        path, std::ios::binary);
    if (!input) {
        Fail("Could not open " +
             path.string());
    }
    input.seekg(0, std::ios::end);
    const std::streamoff size =
        input.tellg();
    Require(
        size >= 0 &&
            static_cast<uint64_t>(size) <=
                (std::numeric_limits<ULONG>::max)(),
        "File is too large to fingerprint: " +
            path.string());
    input.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(
        gsl::narrow_cast<size_t>(size));
    if (!bytes.empty() &&
        !input.read(
            reinterpret_cast<char*>(
                bytes.data()),
            gsl::narrow_cast<std::streamsize>(
                bytes.size()))) {
        Fail("Could not read " +
             path.string());
    }
    return bytes;
}

std::string
Sha256(const std::filesystem::path& path) {
    const auto bytes = ReadBytes(path);
    std::array<UCHAR, 32> digest{};
    auto* const input =
        reinterpret_cast<PUCHAR>(
            const_cast<uint8_t*>(
                bytes.data()));
#pragma warning(suppress : 26492)
    const NTSTATUS status =
        ::BCryptHash(
            BCRYPT_SHA256_ALG_HANDLE,
            nullptr,
            0,
            input,
            gsl::narrow_cast<ULONG>(
                bytes.size()),
            digest.data(),
            gsl::narrow_cast<ULONG>(
                digest.size()));
    Require(
        BCRYPT_SUCCESS(status),
        "BCrypt SHA-256 failed: " +
            Hex(
                gsl::narrow_cast<uint64_t>(
                    status)));
    constexpr std::array<char, 16>
        digits{
            '0', '1', '2', '3',
            '4', '5', '6', '7',
            '8', '9', 'a', 'b',
            'c', 'd', 'e', 'f',
        };
    std::string encoded;
    encoded.reserve(digest.size() * 2);
    for (const uint8_t byte : digest) {
        encoded.push_back(
            gsl::at(
                digits, byte >> 4));
        encoded.push_back(
            gsl::at(
                digits, byte & 15));
    }
    return encoded;
}

Json
FileIdentity(
    const std::filesystem::path& path) {
    return Json{
        {"name",
         path.filename().string()},
        {"size",
         std::filesystem::file_size(
             path)},
        {"sha256", Sha256(path)},
    };
}

std::vector<std::string>
WideListToUtf8(
    const std::vector<std::wstring>& values) {
    std::vector<std::string> output;
    output.reserve(values.size());
    for (const auto& value : values) {
        output.push_back(
            qiqi::WideToUtf8(value));
    }
    return output;
}

std::vector<std::wstring>
Utf8ListToWide(
    const Json& values) {
    Require(
        values.is_array(),
        "Candidate list is not an array");
    std::vector<std::wstring> output;
    output.reserve(values.size());
    for (const auto& value : values) {
        Require(
            value.is_string(),
            "Candidate is not a string");
        std::wstring decoded;
        const HRESULT result =
            qiqi::Utf8ToWideResult(
                value.get_ref<
                    const std::string&>(),
                decoded);
        Require(
            result == S_OK,
            "Candidate contains invalid UTF-8 (" +
                HResultText(result) +
                ")");
        output.push_back(
            std::move(decoded));
    }
    return output;
}

struct ReplayRecord {
    std::string scenario;
    std::wstring code;
    std::vector<std::wstring>
        original_candidates;
    std::vector<std::wstring>
        submitted_candidates;
    std::vector<std::wstring>
        display_candidates;

    bool operator==(
        const ReplayRecord&)
        const = default;

    std::string Key() const {
        return scenario + '\0' +
            qiqi::WideToUtf8(code);
    }
};

Json
EncodeRecord(
    const ReplayRecord& record) {
    Json output = Json::object();
    if (!record.scenario.empty()) {
        output["scenario"] =
            record.scenario;
    }
    output["code"] =
        qiqi::WideToUtf8(record.code);
    output["original"] =
        WideListToUtf8(
            record.original_candidates);
    if (record.submitted_candidates !=
        record.original_candidates) {
        output["submitted"] =
            WideListToUtf8(
                record.submitted_candidates);
    }
    if (record.display_candidates !=
        record.submitted_candidates) {
        output["display"] =
            WideListToUtf8(
                record.display_candidates);
    }
    return output;
}

ReplayRecord
DecodeRecord(
    std::string_view encoded) {
    const Json input =
        Json::parse(encoded);
    Require(
        input.is_object(),
        "Replay record is not an object");
    Require(
        input.contains("code") &&
            input.at("code").is_string(),
        "Replay record has no code");
    Require(
        input.contains("original") &&
            input.at("original").is_array(),
        "Replay record has no original candidates");
    ReplayRecord output;
    if (const auto scenario =
            input.find("scenario");
        scenario != input.end()) {
        Require(
            scenario->is_string(),
            "Replay scenario is not a string");
        output.scenario =
            scenario->get<std::string>();
    }
    const HRESULT decoded =
        qiqi::Utf8ToWideResult(
            input.at("code")
                .get_ref<
                    const std::string&>(),
            output.code);
    Require(
        decoded == S_OK,
        "Replay code contains invalid UTF-8 (" +
            HResultText(decoded) +
            ")");
    output.original_candidates =
        Utf8ListToWide(
            input.at("original"));
    if (const auto submitted =
            input.find("submitted");
        submitted != input.end()) {
        output.submitted_candidates =
            Utf8ListToWide(
                *submitted);
    } else {
        output.submitted_candidates =
            output.original_candidates;
    }
    if (const auto display =
            input.find("display");
        display != input.end()) {
        output.display_candidates =
            Utf8ListToWide(
                *display);
    } else {
        output.display_candidates =
            output.submitted_candidates;
    }
    Require(
        output.original_candidates.size() ==
            output.submitted_candidates.size() &&
        output.submitted_candidates.size() ==
            output.display_candidates.size(),
        "Replay candidate arrays are not aligned");
    return output;
}

ReplayRecord
MakeRecord(
    std::string scenario,
    std::wstring_view code,
    qiqi::CandidateSnapshot snapshot) {
    return {
        .scenario = std::move(scenario),
        .code = std::wstring(code),
        .original_candidates =
            std::move(
                snapshot.original_candidates),
        .submitted_candidates =
            std::move(
                snapshot.submitted_candidates),
        .display_candidates =
            std::move(
                snapshot.display_candidates),
    };
}

struct GeneratedFile {
    std::string file_name;
    uint64_t record_count = 0;
    uint64_t candidate_count = 0;
};

void
WriteRecord(
    std::ofstream& output,
    const ReplayRecord& record,
    GeneratedFile& generated) {
    output
        << EncodeRecord(record).dump()
        << '\n';
    Require(
        output.good(),
        "Could not write replay baseline");
    ++generated.record_count;
    generated.candidate_count +=
        record.submitted_candidates.size();
}

std::set<std::wstring>
EnumerateQueryCodes(
    const qiqi::DictionaryRuntime& runtime) {
    std::set<uint32_t> exact_codes;
    for (const auto& dictionary :
         runtime.MappedDictionaries()) {
        dictionary->ForEachEntry(
            [&](uint32_t code,
                std::wstring_view) {
                exact_codes.insert(code);
            });
    }
    for (const auto& entry :
         qiqi::kSortedBuiltinWubi86Dict) {
        exact_codes.insert(
            entry.packed_code);
    }
    std::set<std::wstring> output;
    for (const uint32_t packed :
         exact_codes) {
        const auto code =
            qiqi::UnpackWubiCode(packed);
        Require(
            !code.empty(),
            "Dictionary contains an invalid code");
        for (size_t length = 1;
             length <= code.size();
             ++length) {
            output.insert(
                code.substr(
                    0, length));
        }
    }
    return output;
}

void
CopyRuntimeData(
    const std::filesystem::path& source,
    const std::filesystem::path& target) {
    std::filesystem::create_directories(
        target);
    for (const auto file :
         kRuntimeDataFiles) {
        const auto from =
            source /
            std::filesystem::path(file);
        Require(
            std::filesystem::is_regular_file(
                from),
            "Missing replay input: " +
                from.string());
        std::filesystem::copy_file(
            from,
            target /
                std::filesystem::path(file),
            std::filesystem::
                copy_options::
                    overwrite_existing);
    }
}

struct ProductionProfile {
    std::string name;
    qiqi::PrimaryDict primary;
    bool enable_extra;
};

GeneratedFile
GenerateProductionProfile(
    const ProductionProfile& profile,
    const std::filesystem::path& runtime_data,
    const std::filesystem::path& output_file) {
    qiqi::QiQiConfig config;
    config.primary_dict =
        profile.primary;
    config.enable_jidian_extra =
        profile.enable_extra;
    qiqi::DictionaryRuntime runtime;
    const auto loaded =
        runtime
            .LoadConfiguredPrimaryDictionaries(
                config,
                runtime_data,
                false);
    if (!SUCCEEDED(loaded.hr) ||
        loaded.loaded_count !=
            (profile.enable_extra
                 ? 2u
                 : 1u)) {
        Fail(
            "Could not load replay dictionary profile " +
            profile.name +
            " (" +
            HResultText(loaded.hr) +
            ", loaded=" +
            std::to_string(
                loaded.loaded_count) +
            ")");
    }
    qiqi::ConversionIndex conversion;
    const HRESULT opened =
        conversion.Open(
            runtime_data / L"conv.idx");
    if (opened != S_OK) {
        Fail(
            "Could not open conversion index for profile " +
            profile.name +
            " (" +
            HResultText(opened) +
            ")");
    }
    const qiqi::CandidateQuery query(
        runtime,
        {
            .enable_code_completion =
                true,
            .output_conversion =
                qiqi::OutputConversion::
                    TraditionalToSimplified,
            .conversion_index =
                &conversion,
        });
    const auto codes =
        EnumerateQueryCodes(runtime);
    GeneratedFile generated{
        .file_name =
            output_file.filename()
                .string(),
    };
    std::ofstream output(
        output_file,
        std::ios::binary |
            std::ios::trunc);
    Require(
        output.is_open(),
        "Could not create " +
            output_file.string());
    for (const auto& code : codes) {
        WriteRecord(
            output,
            MakeRecord(
                {},
                code,
                query.Query(
                    code,
                    code.size() < 4)),
            generated);
    }
    Require(
        generated.record_count ==
            codes.size(),
        "Generated replay record count mismatch");
    return generated;
}

void
AddRuleEntries(
    qiqi::DictionaryRuntime& runtime) {
    runtime.AddEntry(L"abcd", L"普通词甲");
    runtime.AddEntry(L"abcd", L"单");
    runtime.AddEntry(L"abcd", L"普通词乙");
    runtime.AddEntry(L"abcd", L"普通词丙");
    runtime.PinEntry(
        L"abcd", L"普通词乙");
    runtime.AddEntry(
        L"abcd", L"屏蔽词组");
    runtime.BlockEntry(
        L"abcd", L"屏蔽词组");
    runtime.AddEntry(
        L"abcx", L"补全词甲");
    runtime.AddEntry(
        L"abcy", L"补全词乙");
    runtime.AddEntry(
        L"abc", L"精确短码");
}

GeneratedFile
GenerateRuleProfile(
    const std::filesystem::path& runtime_data,
    const std::filesystem::path& output_file) {
    qiqi::DictionaryRuntime runtime;
    AddRuleEntries(runtime);
    runtime.SetDynamicPhraseFreq(
        true);
    const HRESULT first_promotion =
        runtime
            .PromoteUserPhraseFrequencyResult(
            L"abcd",
            L"普通词丙");
    if (FAILED(first_promotion)) {
        Fail(
            "Could not promote first rule fixture phrase (" +
            HResultText(
                first_promotion) +
            ")");
    }
    const HRESULT second_promotion =
        runtime
            .PromoteUserPhraseFrequencyResult(
            L"abcd",
            L"普通词甲");
    if (FAILED(second_promotion)) {
        Fail(
            "Could not promote second rule fixture phrase (" +
            HResultText(
                second_promotion) +
            ")");
    }
    qiqi::ConversionIndex conversion;
    const HRESULT opened =
        conversion.Open(
            runtime_data / L"conv.idx");
    if (opened != S_OK) {
        Fail(
            "Could not open conversion index for rules (" +
            HResultText(opened) +
            ")");
    }
    GeneratedFile generated{
        .file_name =
            output_file.filename()
                .string(),
    };
    std::ofstream output(
        output_file,
        std::ios::binary |
            std::ios::trunc);
    Require(
        output.is_open(),
        "Could not create " +
            output_file.string());
    const qiqi::CandidateQuery normal(
        runtime,
        {
            .enable_code_completion =
                true,
            .output_conversion =
                qiqi::OutputConversion::
                    TraditionalToSimplified,
            .conversion_index =
                &conversion,
        });
    WriteRecord(
        output,
        MakeRecord(
            "pin-promote-block",
            L"abcd",
            normal.Query(
                L"abcd", false)),
        generated);
    WriteRecord(
        output,
        MakeRecord(
            "short-code-before-completion",
            L"abc",
            normal.Query(
                L"abc", true)),
        generated);
    const qiqi::CandidateQuery
        single_character(
            runtime,
            {
                .single_character_mode =
                    true,
                .enable_code_completion =
                    true,
                .output_conversion =
                    qiqi::OutputConversion::
                        TraditionalToSimplified,
                .conversion_index =
                    &conversion,
            });
    WriteRecord(
        output,
        MakeRecord(
            "single-character-position",
            L"abcd",
            single_character.Query(
                L"abcd", false)),
        generated);
    return generated;
}

Json
GeneratedFileJson(
    const GeneratedFile& generated,
    const std::filesystem::path& root) {
    const auto path =
        root /
        std::filesystem::path(
            generated.file_name);
    return Json{
        {"file", generated.file_name},
        {"records",
         generated.record_count},
        {"submitted_candidates",
         generated.candidate_count},
        {"size",
         std::filesystem::file_size(
             path)},
        {"sha256", Sha256(path)},
    };
}

Json
BuildManifest(
    const std::filesystem::path& data_dir,
    const std::filesystem::path& generated_dir,
    const std::vector<GeneratedFile>&
        generated) {
    const Json query = {
        {"single_character_mode", false},
        {"full_code_practice", false},
        {"enable_code_completion", true},
        {"show_code_hint", true},
        {"output_conversion",
         "TraditionalToSimplified"},
        {"maximum_candidates", 50},
    };
    Json inputs = Json::array();
    for (const auto file :
         kRuntimeDataFiles) {
        inputs.push_back(
            FileIdentity(
                data_dir /
                    std::filesystem::path(
                        file)));
    }
    Json profiles = Json::array();
    for (const auto& file :
         generated) {
        auto profile =
            GeneratedFileJson(
                file, generated_dir);
        profile["name"] =
            std::filesystem::path(
                file.file_name)
                .stem()
                .string();
        if (file.file_name ==
            "jidian.jsonl") {
            profile["primary"] =
                "Jidian";
            profile
                ["enable_jidian_extra"] =
                    true;
        } else if (
            file.file_name ==
            "haifeng.jsonl") {
            profile["primary"] =
                "Haifeng";
            profile
                ["enable_jidian_extra"] =
                    false;
        } else {
            profile["fixture"] =
                "candidate-sort-rules-v1";
        }
        profiles.push_back(
            std::move(profile));
    }
    return Json{
        {"format", kBaselineFormat},
        {"generator",
         kGeneratorVersion},
        {"query", query},
        {"inputs", inputs},
        {"profiles", profiles},
        {"thresholds",
         Json{
             {"changed_records", 0},
             {"added_records", 0},
             {"removed_records", 0},
         }},
    };
}

void
WriteManifest(
    const std::filesystem::path& path,
    const Json& manifest) {
    std::ofstream output(
        path,
        std::ios::binary |
            std::ios::trunc);
    Require(
        output.is_open(),
        "Could not create " +
            path.string());
    output << manifest.dump(2) << '\n';
    Require(
        output.good(),
        "Could not write " +
            path.string());
}

Json
GenerateRun(
    const std::filesystem::path& data_dir,
    const std::filesystem::path& output_dir) {
    Require(
        std::filesystem::is_directory(
            data_dir),
        "Candidate replay data directory does not exist: " +
            data_dir.string());
    std::filesystem::create_directories(
        output_dir);
    const ScopedDirectory runtime(
        MakeUniqueTemporaryDirectory(
            "qiqi-candidate-replay"));
    CopyRuntimeData(
        data_dir, runtime.Path());
    const auto clear_cache =
        gsl::finally(
            []() noexcept {
                qiqi::WubiMappedDict::
                    ClearProcessCache();
            });
    std::vector<GeneratedFile>
        generated;
    generated.push_back(
        GenerateProductionProfile(
            {
                .name = "jidian",
                .primary =
                    qiqi::PrimaryDict::
                        Jidian,
                .enable_extra = true,
            },
            runtime.Path(),
            output_dir /
                L"jidian.jsonl"));
    generated.push_back(
        GenerateProductionProfile(
            {
                .name = "haifeng",
                .primary =
                    qiqi::PrimaryDict::
                        Haifeng,
                .enable_extra = false,
            },
            runtime.Path(),
            output_dir /
                L"haifeng.jsonl"));
    generated.push_back(
        GenerateRuleProfile(
            runtime.Path(),
            output_dir /
                L"rules.jsonl"));
    const Json manifest =
        BuildManifest(
            data_dir,
            output_dir,
            generated);
    WriteManifest(
        output_dir /
            L"manifest.json",
        manifest);
    return manifest;
}

Json
ReadJsonFile(
    const std::filesystem::path& path) {
    const auto bytes = ReadBytes(path);
    const std::string text(
        reinterpret_cast<const char*>(
            bytes.data()),
        bytes.size());
    return Json::parse(text);
}

class RecordReader final {
public:
    explicit RecordReader(
        const std::filesystem::path&
            path)
        : path_(path),
          input_(path,
                 std::ios::binary) {
        Require(
            input_.is_open(),
            "Could not open replay baseline: " +
                path.string());
        Advance();
    }

    const std::optional<ReplayRecord>&
    Current() const noexcept {
        return current_;
    }

    void Advance() {
        std::string line;
        while (
            std::getline(input_, line)) {
            ++line_number_;
            Require(
                !line.empty(),
                "Replay baseline contains an empty line in " +
                    path_.string());
            current_ =
                DecodeRecord(line);
            if (previous_key_ &&
                *previous_key_ >=
                    current_->Key()) {
                Fail(
                    "Replay baseline is not strictly sorted in " +
                    path_.string() +
                    " at line " +
                    std::to_string(
                        line_number_));
            }
            previous_key_ =
                current_->Key();
            return;
        }
        if (!input_.eof() &&
            input_.bad()) {
            Fail(
                "Could not read replay baseline: " +
                path_.string());
        }
        current_.reset();
    }

private:
    std::filesystem::path path_;
    std::ifstream input_;
    size_t line_number_ = 0;
    std::optional<ReplayRecord>
        current_;
    std::optional<std::string>
        previous_key_;
};

bool
SameCandidateSet(
    const std::vector<std::wstring>&
        left,
    const std::vector<std::wstring>&
        right) {
    return std::multiset<std::wstring>(
               left.begin(),
               left.end()) ==
        std::multiset<std::wstring>(
            right.begin(),
            right.end());
}

size_t
MovedCandidates(
    const std::vector<std::wstring>&
        before,
    const std::vector<std::wstring>&
        after) {
    size_t moved = 0;
    for (size_t index = 0;
         index < before.size();
         ++index) {
        const auto found =
            std::ranges::find(
                after,
                gsl::at(before, index));
        if (found != after.end() &&
            gsl::narrow_cast<size_t>(
                found - after.begin()) !=
                index) {
            ++moved;
        }
    }
    return moved;
}

std::string
FirstCandidate(
    const std::vector<std::wstring>&
        values) {
    return values.empty()
        ? "<empty>"
        : qiqi::WideToUtf8(
              values.front());
}

std::string
CandidateSummary(
    const std::vector<std::wstring>&
        values) {
    std::string output = "[";
    const size_t count =
        std::min<size_t>(
            values.size(), 5);
    for (size_t index = 0;
         index < count;
         ++index) {
        if (index != 0) {
            output += ", ";
        }
        output +=
            qiqi::WideToUtf8(
                gsl::at(
                    values,
                    index));
    }
    if (count < values.size()) {
        output +=
            ", ...(" +
            std::to_string(
                values.size() -
                count) +
            " more)";
    }
    output += "]";
    return output;
}

std::string
RecordName(
    const ReplayRecord& record) {
    const auto code =
        qiqi::WideToUtf8(record.code);
    return record.scenario.empty()
        ? code
        : record.scenario + ":" +
            code;
}

struct DiffSummary {
    uint64_t checked_records = 0;
    uint64_t added_records = 0;
    uint64_t removed_records = 0;
    uint64_t changed_records = 0;
    uint64_t short_code_changes = 0;
    uint64_t exact_code_changes = 0;
    uint64_t first_choice_changes = 0;
    uint64_t submitted_set_changes = 0;
    uint64_t visible_set_changes = 0;
    uint64_t original_changes = 0;
    uint64_t submitted_position_moves = 0;
    uint64_t display_changes = 0;
    uint64_t exact_code_downgrades = 0;
    size_t reported_differences = 0;
};

void
ReportDifference(
    std::string_view file,
    const std::optional<ReplayRecord>&
        before,
    const std::optional<ReplayRecord>&
        after,
    DiffSummary& summary) {
    if (summary.reported_differences >=
        kMaximumReportedDifferences) {
        return;
    }
    ++summary.reported_differences;
    if (!before) {
        std::cerr
            << "  added " << file
            << " "
            << RecordName(*after)
            << " candidates="
            << CandidateSummary(
                   after
                       ->submitted_candidates)
            << '\n';
        return;
    }
    if (!after) {
        std::cerr
            << "  removed " << file
            << " "
            << RecordName(*before)
            << " candidates="
            << CandidateSummary(
                   before
                       ->submitted_candidates)
            << '\n';
        return;
    }
    std::cerr
        << "  changed " << file
        << " "
        << RecordName(*before)
        << " first="
        << FirstCandidate(
               before
                   ->submitted_candidates)
        << " -> "
        << FirstCandidate(
               after
                   ->submitted_candidates)
        << " submitted="
        << CandidateSummary(
               before
                   ->submitted_candidates)
        << " -> "
        << CandidateSummary(
               after
                   ->submitted_candidates)
        << '\n';
}

void
AccountRecordDifference(
    const ReplayRecord& before,
    const ReplayRecord& after,
    DiffSummary& summary) {
    ++summary.changed_records;
    if (before.code.size() < 4) {
        ++summary.short_code_changes;
    } else {
        ++summary.exact_code_changes;
    }
    if (FirstCandidate(
            before
                .submitted_candidates) !=
        FirstCandidate(
            after
                .submitted_candidates)) {
        ++summary.first_choice_changes;
        if (before.code.size() == 4 &&
            !before
                .submitted_candidates
                .empty()) {
            const auto old_first =
                std::ranges::find(
                    after
                        .submitted_candidates,
                    before
                        .submitted_candidates
                        .front());
            if (old_first !=
                    after
                        .submitted_candidates
                        .end() &&
                old_first !=
                    after
                        .submitted_candidates
                        .begin()) {
                ++summary
                    .exact_code_downgrades;
            }
        }
    }
    if (!SameCandidateSet(
            before
                .submitted_candidates,
            after
                .submitted_candidates)) {
        ++summary
            .submitted_set_changes;
    }
    if (!SameCandidateSet(
            before.display_candidates,
            after.display_candidates)) {
        ++summary
            .visible_set_changes;
    }
    if (before.original_candidates !=
        after.original_candidates) {
        ++summary.original_changes;
    }
    if (before.display_candidates !=
        after.display_candidates) {
        ++summary.display_changes;
    }
    summary
        .submitted_position_moves +=
        MovedCandidates(
            before
                .submitted_candidates,
            after
                .submitted_candidates);
}

DiffSummary
CompareFiles(
    std::string_view file,
    const std::filesystem::path&
        baseline,
    const std::filesystem::path&
        current) {
    RecordReader baseline_reader(
        baseline);
    RecordReader current_reader(
        current);
    DiffSummary summary;
    while (baseline_reader.Current() ||
           current_reader.Current()) {
        const auto& before =
            baseline_reader.Current();
        const auto& after =
            current_reader.Current();
        if (!before) {
            ++summary.added_records;
            ReportDifference(
                file, before, after,
                summary);
            current_reader.Advance();
            continue;
        }
        if (!after) {
            ++summary.removed_records;
            ReportDifference(
                file, before, after,
                summary);
            baseline_reader.Advance();
            continue;
        }
        if (before->Key() <
            after->Key()) {
            ++summary.removed_records;
            ReportDifference(
                file, before, after,
                summary);
            baseline_reader.Advance();
            continue;
        }
        if (after->Key() <
            before->Key()) {
            ++summary.added_records;
            ReportDifference(
                file, before, after,
                summary);
            current_reader.Advance();
            continue;
        }
        ++summary.checked_records;
        if (*before != *after) {
            AccountRecordDifference(
                *before, *after, summary);
            ReportDifference(
                file, before, after,
                summary);
        }
        baseline_reader.Advance();
        current_reader.Advance();
    }
    return summary;
}

DiffSummary
AddSummaries(
    const DiffSummary& left,
    const DiffSummary& right) {
    DiffSummary output = left;
    output.checked_records +=
        right.checked_records;
    output.added_records +=
        right.added_records;
    output.removed_records +=
        right.removed_records;
    output.changed_records +=
        right.changed_records;
    output.short_code_changes +=
        right.short_code_changes;
    output.exact_code_changes +=
        right.exact_code_changes;
    output.first_choice_changes +=
        right.first_choice_changes;
    output.submitted_set_changes +=
        right.submitted_set_changes;
    output.visible_set_changes +=
        right.visible_set_changes;
    output.original_changes +=
        right.original_changes;
    output.submitted_position_moves +=
        right
            .submitted_position_moves;
    output.display_changes +=
        right.display_changes;
    output.exact_code_downgrades +=
        right.exact_code_downgrades;
    output.reported_differences +=
        right.reported_differences;
    return output;
}

void
PrintSummary(
    const DiffSummary& summary) {
    const auto rate =
        [&](uint64_t count) {
            const double divisor =
                summary.checked_records != 0
                    ? gsl::narrow_cast<double>(
                        summary.checked_records)
                    : 1.0;
            std::ostringstream output;
            output << std::fixed
                   << std::setprecision(4)
                   << (100.0 *
                       gsl::narrow_cast<
                           double>(count) /
                       divisor);
            return output.str();
        };
    std::cerr
        << "  checked=" <<
        summary.checked_records
        << ", added=" <<
        summary.added_records
        << ", removed=" <<
        summary.removed_records
        << ", changed=" <<
        summary.changed_records
        << '\n'
        << "  short_code_changes=" <<
        summary.short_code_changes
        << ", exact_code_changes=" <<
        summary.exact_code_changes
        << ", first_choice_changes=" <<
        summary.first_choice_changes
        << ", first_choice_rate=" <<
        rate(
            summary
                .first_choice_changes)
        << '%'
        << ", exact_code_downgrades=" <<
        summary.exact_code_downgrades
        << '\n'
        << "  submitted_set_changes=" <<
        summary.submitted_set_changes
        << ", submitted_position_moves=" <<
        summary.submitted_position_moves
        << ", visible_set_changes=" <<
        summary.visible_set_changes
        << ", display_changes=" <<
        summary.display_changes
        << ", original_changes=" <<
        summary.original_changes
        << '\n';
}

Json
InputIdentity(
    const Json& manifest) {
    return Json{
        {"format",
         manifest.at("format")},
        {"generator",
         manifest.at("generator")},
        {"query",
         manifest.at("query")},
        {"inputs",
         manifest.at("inputs")},
        {"thresholds",
         manifest.at("thresholds")},
    };
}

bool
CheckBaseline(
    const std::filesystem::path&
        baseline_dir,
    const std::filesystem::path&
        current_dir,
    const Json& current_manifest) {
    const auto baseline_manifest =
        ReadJsonFile(
            baseline_dir /
            L"manifest.json");
    bool failed = false;
    if (InputIdentity(
            baseline_manifest) !=
        InputIdentity(
            current_manifest)) {
        std::cerr
            << "[FAIL] Candidate replay inputs, query configuration, or thresholds changed.\n"
            << "  Run the explicit update command and review the generated diff before committing.\n";
        failed = true;
    }
    DiffSummary total;
    constexpr std::array<
        std::string_view, 3>
        files{
            "jidian.jsonl",
            "haifeng.jsonl",
            "rules.jsonl",
        };
    for (const auto file : files) {
        const auto summary =
            CompareFiles(
                file,
                baseline_dir /
                    std::filesystem::path(
                        file),
                current_dir /
                    std::filesystem::path(
                        file));
        total = AddSummaries(
            total, summary);
    }
    if (total.added_records != 0 ||
        total.removed_records != 0 ||
        total.changed_records != 0) {
        std::cerr
            << "[FAIL] Candidate replay differs from the approved baseline.\n";
        PrintSummary(total);
        failed = true;
    }
    const auto baseline_profiles =
        baseline_manifest.at(
            "profiles");
    const auto current_profiles =
        current_manifest.at(
            "profiles");
    if (baseline_profiles !=
        current_profiles) {
        std::cerr
            << "[FAIL] Candidate replay manifest counts or result fingerprints changed.\n";
        failed = true;
    }
    return !failed;
}

void
InstallGeneratedBaseline(
    const std::filesystem::path&
        generated_dir,
    const std::filesystem::path&
        baseline_dir) {
    std::filesystem::create_directories(
        baseline_dir);
    constexpr std::array<
        std::wstring_view, 4>
        files{
            L"jidian.jsonl",
            L"haifeng.jsonl",
            L"rules.jsonl",
            L"manifest.json",
        };
    for (const auto file : files) {
        const auto source =
            generated_dir /
                std::filesystem::path(
                    file);
        const auto target =
            baseline_dir /
                std::filesystem::path(
                    file);
        const auto temporary =
            std::filesystem::path(
                target.wstring() +
                L".tmp");
        std::filesystem::copy_file(
            source,
            temporary,
            std::filesystem::
                copy_options::
                    overwrite_existing);
        if (!::MoveFileExW(
                temporary.c_str(),
                target.c_str(),
                MOVEFILE_REPLACE_EXISTING |
                    MOVEFILE_WRITE_THROUGH)) {
            Fail(
                "Could not replace replay baseline file " +
                target.string() +
                " (error=" +
                std::to_string(
                    ::GetLastError()) +
                ")");
        }
    }
}

void
PrintUsage(
    std::wstring_view executable) {
    std::cerr
        << "Usage:\n"
        << "  "
        << qiqi::WideToUtf8(
               executable)
        << " --check <data-dir> <baseline-dir>\n"
        << "  "
        << qiqi::WideToUtf8(
               executable)
        << " --update <data-dir> <baseline-dir>\n";
}

void
RunComparatorProbe() {
    DiffSummary summary;
    const ReplayRecord before{
        .scenario = "probe",
        .code = L"abcd",
        .original_candidates =
            {L"a", L"b", L"c"},
        .submitted_candidates =
            {L"a", L"b", L"c"},
        .display_candidates =
            {L"a", L"b", L"c"},
    };
    ReplayRecord after = before;
    after.submitted_candidates =
        {L"b", L"a"};
    after.display_candidates =
        after.submitted_candidates;
    after.original_candidates =
        after.submitted_candidates;
    AccountRecordDifference(
        before, after, summary);
    Require(
        summary.changed_records == 1 &&
            summary
                .first_choice_changes ==
                1 &&
            summary
                .submitted_set_changes ==
                1 &&
            summary
                .submitted_position_moves ==
                2,
        "Replay comparator probe failed");
}

int
Run(
    int argc,
    wchar_t** argv) {
    if (argc != 4) {
        PrintUsage(
            argc > 0
                ? argv[0]
                : L"qiqi_candidate_replay_test");
        return 2;
    }
    const std::wstring_view mode =
        argv[1];
    if (mode != L"--check" &&
        mode != L"--update") {
        PrintUsage(argv[0]);
        return 2;
    }
    RunComparatorProbe();
    const std::filesystem::path
        data_dir(argv[2]);
    const std::filesystem::path
        baseline_dir(argv[3]);
    const ScopedDirectory generated(
        MakeUniqueTemporaryDirectory(
            "qiqi-candidate-generated"));
    const Json manifest =
        GenerateRun(
            data_dir,
            generated.Path());
    if (mode == L"--update") {
        InstallGeneratedBaseline(
            generated.Path(),
            baseline_dir);
        std::cout
            << "[PASS] Wrote candidate replay baseline to "
            << baseline_dir
            << ". Review the generated files before committing.\n";
        return 0;
    }
    if (!std::filesystem::
            is_directory(
                baseline_dir)) {
        Fail(
            "Candidate replay baseline directory is missing: " +
            baseline_dir.string());
    }
    if (!CheckBaseline(
            baseline_dir,
            generated.Path(),
            manifest)) {
        return 1;
    }
    std::cout
        << "[PASS] Candidate replay matches the approved Jidian, Haifeng and sorting-rule baseline.\n";
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        return Run(argc, argv);
    } catch (const Json::exception&
                 error) {
        std::cerr
            << "[FAIL] Candidate replay JSON error: "
            << error.what() << '\n';
    } catch (const std::filesystem::
                 filesystem_error& error) {
        std::cerr
            << "[FAIL] Candidate replay filesystem error: "
            << error.what() << '\n';
    } catch (const std::exception&
                 error) {
        std::cerr
            << "[FAIL] Candidate replay failed: "
            << error.what() << '\n';
    }
    return 1;
}
