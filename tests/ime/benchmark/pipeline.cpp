// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/platform/fileutil.h"
#include "common/support/dictcodec.h"
#include "common/version.h"
#include "ime/benchmark/support.h"
#include "ime/testutil.h"

#include <gsl/gsl>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <windows.h>

namespace {

using Json = nlohmann::ordered_json;
using Clock = std::chrono::steady_clock;

constexpr unsigned int kSchema = 1;
constexpr size_t kPageSize = 7;
constexpr uint64_t kFnvOffset =
    14'695'981'039'346'560'937ULL;
constexpr uint64_t kFnvPrime =
    1'099'511'628'211;

struct BenchmarkProfile {
    size_t repeat;
    size_t warmup;
    size_t rounds;
    DWORD cooldown_ms;
};

constexpr BenchmarkProfile
    kCheckProfile{
        120,
        10,
        3,
        0,
    };
constexpr BenchmarkProfile
    kFullProfile{
        500,
        100,
        3,
        10'000,
    };

enum class WorkloadKind : uint8_t {
    Ordinary,
    MultiFilter,
};

struct Workload {
    std::string_view id;
    std::wstring_view input;
    std::string_view path;
    WorkloadKind kind;
};

constexpr std::array
    kWorkloads{
        Workload{
            "completion_1",
            L"a",
            "completion",
            WorkloadKind::Ordinary,
        },
        Workload{
            "completion_2",
            L"ab",
            "completion",
            WorkloadKind::Ordinary,
        },
        Workload{
            "completion_3",
            L"xxy",
            "completion",
            WorkloadKind::Ordinary,
        },
        Workload{
            "exact_4",
            L"aaaa",
            "exact",
            WorkloadKind::Ordinary,
        },
        Workload{
            "wildcard_3",
            L"xzz",
            "wildcard",
            WorkloadKind::Ordinary,
        },
        Workload{
            "reverse_lookup_2",
            L"zni",
            "reverse_lookup",
            WorkloadKind::Ordinary,
        },
        Workload{
            "multi_filter_exact_4",
            L"aaaa",
            "multi_filter",
            WorkloadKind::MultiFilter,
        },
    };

enum class TimingMode :
    uint8_t {
    FinalKey,
    FullTyping,
};

constexpr std::array kModes{
    TimingMode::FinalKey,
    TimingMode::FullTyping,
};

[[noreturn]] void Fail(
    std::string message) {
    throw std::runtime_error(
        std::move(message));
}

void Require(
    bool condition,
    std::string_view message) {
    if (!condition) {
        Fail(std::string(message));
    }
}

std::string_view
ModeName(
    TimingMode mode) noexcept {
    return mode ==
                   TimingMode::
                       FinalKey
        ? "final_key"
        : "full_typing";
}

uint32_t
VirtualKey(
    wchar_t value) noexcept {
    return value >= L'a' &&
                   value <= L'z'
        ? gsl::narrow_cast<uint32_t>(
              value - L'a' + L'A')
        : gsl::narrow_cast<uint32_t>(
              value);
}

uint64_t
Nanoseconds(
    Clock::time_point start,
    Clock::time_point end) noexcept {
    return gsl::narrow_cast<uint64_t>(
        std::chrono::duration_cast<
            std::chrono::nanoseconds>(
            end - start)
            .count());
}

constexpr uint64_t
AppendHash(
    uint64_t hash,
    std::wstring_view value) noexcept {
    for (const wchar_t character :
         value) {
        hash ^=
            gsl::narrow_cast<uint16_t>(
                character);
        hash *= kFnvPrime;
    }
    return hash;
}

struct SampleResult {
    uint64_t elapsed_ns = 0;
    size_t candidate_count = 0;
    uint64_t candidate_checksum =
        kFnvOffset;
};

SampleResult
CaptureResult(
    uint64_t elapsed_ns,
    const qiqi::KeyProcessResult&
        result,
    const qiqi::WubiEngine&
        engine) noexcept {
    SampleResult sample;
    sample.elapsed_ns =
        elapsed_ns;
    sample.candidate_checksum ^=
        gsl::narrow_cast<uint64_t>(
            std::to_underlying(
                result.action));
    sample.candidate_checksum *=
        kFnvPrime;
    if (!result.committed_text
             .empty()) {
        sample.candidate_count = 1;
        sample.candidate_checksum =
            AppendHash(
                sample
                    .candidate_checksum,
                result.committed_text);
        return sample;
    }
    const auto& candidates =
        engine.AllCandidates();
    sample.candidate_count =
        candidates.size();
    for (const auto& candidate :
         candidates) {
        sample.candidate_checksum =
            AppendHash(
                sample
                    .candidate_checksum,
                candidate);
    }
    return sample;
}

void
PrepareFixture(
    qiqi::test::benchmark::
        QueryFixture& fixture,
    const Workload& workload) {
    if (workload.kind !=
        WorkloadKind::MultiFilter) {
        return;
    }
    qiqi::KeyProcessResult update;
    Require(
        fixture.Engine()
                .SetCandidateFilters(
                    true,
                    true,
                    update,
                    fixture
                            .DataPath() /
                        L"full.idx") ==
            S_OK,
        "Could not enable pipeline benchmark filter");
}

SampleResult
MeasureIteration(
    qiqi::test::benchmark::
        QueryFixture& fixture,
    const Workload& workload,
    TimingMode mode) {
    auto& engine =
        fixture.Engine();
    engine.Reset();
    const auto input =
        workload.input;
    Require(
        !input.empty(),
        "Pipeline benchmark input is empty");
    if (mode ==
        TimingMode::FinalKey) {
        for (size_t index = 0;
             index + 1 < input.size();
             ++index) {
            const auto result =
                engine.ProcessKey(
                    VirtualKey(
                        gsl::at(
                            input,
                            index)));
            Require(
                result.action !=
                    qiqi::KeyActionType::
                        PassThrough,
                "Pipeline benchmark prefix was not consumed");
        }
        const auto start =
            Clock::now();
        const auto result =
            engine.ProcessKey(
                VirtualKey(
                    input.back()));
        const auto end =
            Clock::now();
        Require(
            result.action !=
                qiqi::KeyActionType::
                    PassThrough,
            "Pipeline benchmark final key was not consumed");
        return CaptureResult(
            Nanoseconds(
                start, end),
            result,
            engine);
    }
    const auto start =
        Clock::now();
    qiqi::KeyProcessResult result;
    for (const wchar_t key :
         input) {
        result =
            engine.ProcessKey(
                VirtualKey(key));
        Require(
            result.action !=
                qiqi::KeyActionType::
                    PassThrough,
            "Pipeline benchmark key was not consumed");
    }
    const auto end =
        Clock::now();
    return CaptureResult(
        Nanoseconds(
            start, end),
        result,
        engine);
}

Json
SummarizeRound(
    const std::vector<uint64_t>&
        source,
    size_t candidate_count,
    uint64_t candidate_checksum,
    const BenchmarkProfile&
        profile) {
    Require(
        source.size() ==
            profile.repeat,
        "Pipeline benchmark sample count mismatch");
    auto sorted = source;
    std::ranges::sort(sorted);
    const auto percentile =
        [&](size_t percent) {
            const size_t rank =
                (sorted.size() *
                         percent +
                     99) /
                    100;
            return gsl::at(
                sorted, rank - 1);
        };
    return Json{
        {"samples",
         sorted.size()},
        {"warmup",
         profile.warmup},
        {"p50_ns",
         percentile(50)},
        {"p95_ns",
         percentile(95)},
        {"p99_ns",
         percentile(99)},
        {"max_ns",
         sorted.back()},
        {"candidate_count",
         candidate_count},
        {"candidate_checksum",
         candidate_checksum},
    };
}

Json
MeasureRound(
    const std::filesystem::path&
        data,
    const Workload& workload,
    TimingMode mode,
    const BenchmarkProfile&
        profile) {
    qiqi::test::benchmark::
        QueryFixture fixture(
            data,
            false,
            kPageSize);
    PrepareFixture(
        fixture, workload);
    for (size_t iteration = 0;
         iteration < profile.warmup;
         ++iteration) {
        const auto result =
            MeasureIteration(
                fixture,
                workload,
                mode);
        Require(
            result.candidate_count >
                0,
            "Pipeline benchmark warmup produced no candidates");
    }
    std::vector<uint64_t>
        durations;
    durations.reserve(
        profile.repeat);
    size_t candidate_count = 0;
    uint64_t checksum = 0;
    for (size_t iteration = 0;
         iteration < profile.repeat;
         ++iteration) {
        const auto result =
            MeasureIteration(
                fixture,
                workload,
                mode);
        Require(
            result.candidate_count >
                0,
            "Pipeline benchmark produced no candidates");
        if (iteration == 0) {
            candidate_count =
                result
                    .candidate_count;
            checksum =
                result
                    .candidate_checksum;
        } else {
            Require(
                result
                            .candidate_count ==
                        candidate_count &&
                    result
                            .candidate_checksum ==
                        checksum,
                "Pipeline benchmark candidate result changed");
        }
        durations.push_back(
            result.elapsed_ns);
    }
    return SummarizeRound(
        durations,
        candidate_count,
        checksum,
        profile);
}

uint64_t
MedianMetric(
    const std::vector<Json>&
        rounds,
    std::string_view field) {
    std::vector<uint64_t>
        values;
    values.reserve(
        rounds.size());
    for (const auto& round :
         rounds) {
        values.push_back(
            round.at(field)
                .template get<
                    uint64_t>());
    }
    std::ranges::sort(values);
    return gsl::at(
        values,
        values.size() / 2);
}

Json
MeasureAll(
    const std::filesystem::path&
        data,
    const BenchmarkProfile&
        profile) {
    Json output = Json::array();
    for (const auto& workload :
         kWorkloads) {
        for (const auto mode :
             kModes) {
            output.push_back(
                Json{
                    {"case",
                     workload.id},
                    {"path",
                     workload.path},
                    {"input_length",
                     workload
                         .input
                         .size()},
                    {"mode",
                     ModeName(
                         mode)},
                    {"rounds",
                     Json::array()},
                });
        }
    }
    for (size_t round = 0;
         round < profile.rounds;
         ++round) {
        size_t profile_index = 0;
        for (const auto& workload :
             kWorkloads) {
            for (const auto mode :
                 kModes) {
                auto& entry =
                    output.at(
                        profile_index++);
                entry["rounds"]
                    .push_back(
                        MeasureRound(
                            data,
                            workload,
                            mode,
                            profile));
            }
        }
        if (round + 1 <
                profile.rounds &&
            profile.cooldown_ms >
                0) {
            ::Sleep(
                profile
                    .cooldown_ms);
        }
    }
    for (auto& entry :
         output) {
        const auto& rounds =
            entry.at("rounds")
                .get_ref<
                    const Json::
                        array_t&>();
        std::vector<Json>
            round_values;
        round_values.reserve(
            rounds.size());
        for (const auto& round :
             rounds) {
            round_values
                .push_back(round);
        }
        const auto checksum =
            gsl::at(
                round_values,
                0)
                .at(
                    "candidate_checksum");
        const auto count =
            gsl::at(
                round_values,
                0)
                .at(
                    "candidate_count");
        for (const auto& round :
             round_values) {
            Require(
                round.at(
                         "candidate_checksum") ==
                        checksum &&
                    round.at(
                             "candidate_count") ==
                        count,
                "Pipeline benchmark changed between rounds");
        }
        entry["summary"] =
            Json{
                {"p50_ns",
                 MedianMetric(
                     round_values,
                     "p50_ns")},
                {"p95_ns",
                 MedianMetric(
                     round_values,
                     "p95_ns")},
                {"p99_ns",
                 MedianMetric(
                     round_values,
                     "p99_ns")},
                {"max_ns",
                 MedianMetric(
                     round_values,
                     "max_ns")},
                {"candidate_count",
                 count},
                {"candidate_checksum",
                 checksum},
            };
    }
    return output;
}

Json
CaseSetManifest() {
    Json output = Json::array();
    for (const auto& workload :
         kWorkloads) {
        output.push_back(
            Json{
                {"id",
                 workload.id},
                {"path",
                 workload.path},
                {"input_length",
                 workload.input
                     .size()},
            });
    }
    return output;
}

int
Run(
    const std::filesystem::path&
        data_dir,
    const std::optional<
        std::filesystem::path>&
        report_path,
    const BenchmarkProfile&
        profile,
    std::string_view profile_name) {
    Require(
        std::filesystem::
            is_directory(data_dir),
        "Pipeline benchmark data directory does not exist");
    const qiqi::test::
        ScopedTemporaryDirectory isolated(
            "qiqi-pipeline-benchmark");
    for (const auto name :
         std::to_array(
             {L"wubi86_jidian.txt",
              L"wubi86_jidian_extra.txt",
              L"conv.idx",
              L"full.idx",
              L"pinyin.idx",
              L"charset.idx"})) {
        std::filesystem::
            copy_file(
                data_dir /
                    std::filesystem::
                        path(name),
                isolated.Path() /
                    std::filesystem::
                        path(name),
                std::filesystem::
                    copy_options::
                        overwrite_existing);
    }
    qiqi::WubiMappedDict::
        ClearProcessCache();
    const Json report{
        {"format",
         "qiqiime.input-pipeline-benchmark"},
        {"schema", kSchema},
        {"version",
         qiqi::version::
             kFullVersion},
        {"architecture",
         qiqi::version::kArch},
        {"profile",
         profile_name},
        {"page_size",
         kPageSize},
        {"repeat",
         profile.repeat},
        {"warmup",
         profile.warmup},
        {"rounds",
         profile.rounds},
        {"cooldown_ms",
         profile.cooldown_ms},
        {"cases",
         CaseSetManifest()},
        {"profiles",
         MeasureAll(
             isolated.Path(),
             profile)},
        {"methodology",
         Json{
             {"timing",
              "steady_clock_ns external wall clock"},
             {"round_summary",
              "median nearest-rank P50/P95/P99/max across rounds"},
             {"result_stability",
              true},
             {"query_benchmark",
              "QiQiQueryBenchmarkTest"},
         }},
        {"acceptance_complete",
         false},
        {"privacy",
         Json{
             {"contains_literal_input_codes",
              false},
             {"contains_candidates",
              false},
             {"contains_paths",
              false},
         }},
    };
    const auto serialized =
        report.dump() + "\n";
    if (report_path) {
        if (!report_path
                 ->parent_path()
                 .empty()) {
            std::filesystem::
                create_directories(
                    report_path
                        ->parent_path());
        }
        const HRESULT written =
            qiqi::
                WriteFileAtomicallyResult(
                    *report_path,
                    qiqi::codec::
                        AsByteSpan(
                            serialized));
        Require(
            written == S_OK,
            "Could not write pipeline benchmark report (hr=" +
                std::to_string(
                    written) +
                ")");
    }
    std::cout
        << "[BENCH] "
        << serialized;
    return 0;
}

} // namespace

int wmain(
    int argc,
    wchar_t** argv) {
    if (argc < 0 ||
        (argc > 0 && !argv)) {
        std::fputs(
            "[FAIL] Pipeline benchmark received invalid command-line arguments.\n",
            stderr);
        return 2;
    }
    try {
        const std::span args(
            argv,
            gsl::narrow_cast<size_t>(
                argc));
        if ((argc != 3 &&
             argc != 5) ||
            (std::wstring_view(
                 gsl::at(args, 1)) !=
                 L"--check" &&
             std::wstring_view(
                 gsl::at(args, 1)) !=
                 L"--benchmark")) {
            std::cerr
                << "Usage: qiqi_pipeline_benchmark_test (--check|--benchmark) <data-dir> [--report <output.json>]\n";
            return 2;
        }
        std::optional<
            std::filesystem::path>
            report_path;
        if (argc == 5) {
            if (std::wstring_view(
                    gsl::at(args, 3)) !=
                L"--report") {
                std::cerr
                    << "Usage: qiqi_pipeline_benchmark_test (--check|--benchmark) <data-dir> [--report <output.json>]\n";
                return 2;
            }
            report_path =
                std::filesystem::path(
                    gsl::at(args, 4));
        }
        const bool full =
            std::wstring_view(
                gsl::at(args, 1)) ==
            L"--benchmark";
        return Run(
            std::filesystem::path(
                gsl::at(args, 2)),
            report_path,
            full
                ? kFullProfile
                : kCheckProfile,
            full
                ? "reference"
                : "check");
    } catch (const std::exception&
                 error) {
        std::cerr
            << "[FAIL] Pipeline benchmark failed: "
            << error.what()
            << '\n';
        return 1;
    }
}
