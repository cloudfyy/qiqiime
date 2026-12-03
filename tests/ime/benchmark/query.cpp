// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/etw.h"
#include "common/log/logger.h"
#include "common/log/metric.h"
#include "common/platform/fileutil.h"
#include "common/version.h"
#include "ime/engine/engine.h"
#include "ime/engine/dict.h"
#include "tools/logmonitor/collector.h"

#include <bcrypt.h>
#include <gsl/gsl>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>
#include <windows.h>

namespace {

using Json = nlohmann::ordered_json;
using Clock = std::chrono::steady_clock;

constexpr unsigned int kSchema = 1;
constexpr size_t kWarmup = 10;
constexpr size_t kSamples = 120;
constexpr std::array<std::wstring_view, 6>
    kInputFiles{
        L"wubi86_jidian.txt",
        L"wubi86_jidian_extra.txt",
        L"wubi86_haifeng.txt",
        L"conv.idx",
        L"full.idx",
        L"pinyin.idx",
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

class ScopedDirectory final {
public:
    explicit ScopedDirectory(
        std::filesystem::path path)
        : path_(std::move(path)) {
        std::filesystem::create_directories(
            path_);
    }
    ~ScopedDirectory() noexcept {
        try {
            std::error_code error;
            std::ignore =
                std::filesystem::remove_all(
                    path_, error);
            if (error) {
                std::cerr
                    << "[WARN] Query benchmark cleanup failed for "
                    << path_ << ": "
                    << error.message()
                    << '\n';
            }
        } catch (...) {
            std::cerr
                << "[WARN] Query benchmark cleanup threw\n";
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
TemporaryDirectory(
    std::string_view name) {
    return std::filesystem::
               temp_directory_path() /
        (std::string(name) + "_" +
         std::to_string(
             ::GetCurrentProcessId()) +
         "_" +
         std::to_string(
             ::GetTickCount64()));
}

std::vector<uint8_t>
ReadBytes(
    const std::filesystem::path& path) {
    std::ifstream input(
        path, std::ios::binary);
    Require(
        input.is_open(),
        "Could not open benchmark input " +
            path.string());
    input.seekg(0, std::ios::end);
    const std::streamoff length =
        input.tellg();
    Require(
        length >= 0 &&
            gsl::narrow_cast<uint64_t>(
                length) <=
                (std::numeric_limits<
                    ULONG>::max)(),
        "Benchmark input is too large " +
            path.string());
    input.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(
        gsl::narrow_cast<size_t>(
            length));
    if (!bytes.empty()) {
        input.read(
            reinterpret_cast<char*>(
                bytes.data()),
            gsl::narrow_cast<std::streamsize>(
                bytes.size()));
        Require(
            input.good(),
            "Could not read benchmark input " +
                path.string());
    }
    return bytes;
}

std::string
Sha256(
    const std::filesystem::path& path) {
    const auto bytes = ReadBytes(path);
    std::array<UCHAR, 32> digest{};
#pragma warning(suppress : 26492)
    const NTSTATUS status =
        ::BCryptHash(
            BCRYPT_SHA256_ALG_HANDLE,
            nullptr,
            0,
            reinterpret_cast<PUCHAR>(
                const_cast<uint8_t*>(
                    bytes.data())),
            gsl::narrow_cast<ULONG>(
                bytes.size()),
            digest.data(),
            gsl::narrow_cast<ULONG>(
                digest.size()));
    Require(
        BCRYPT_SUCCESS(status),
        "BCryptHash failed with NTSTATUS " +
            std::to_string(status));
    constexpr std::array<char, 16>
        digits{
            '0', '1', '2', '3',
            '4', '5', '6', '7',
            '8', '9', 'a', 'b',
            'c', 'd', 'e', 'f',
        };
    std::string output;
    output.reserve(64);
    for (const uint8_t byte : digest) {
        output.push_back(
            gsl::at(digits, byte >> 4));
        output.push_back(
            gsl::at(digits, byte & 15));
    }
    return output;
}

void
CopyInputs(
    const std::filesystem::path& source,
    const std::filesystem::path& target) {
    std::filesystem::create_directories(
        target);
    for (const auto name : kInputFiles) {
        const auto from =
            source /
            std::filesystem::path(name);
        const auto to =
            target /
            std::filesystem::path(name);
        Require(
            std::filesystem::
                is_regular_file(from),
            "Missing query benchmark input " +
                from.string());
        std::filesystem::copy_file(
            from,
            to,
            std::filesystem::
                copy_options::
                    overwrite_existing);
    }
}

struct Durations {
    std::vector<uint64_t> values;
    uint64_t candidates = 0;
    uint64_t work_items = 0;
    uint64_t cache_hits = 0;
    uint64_t truncations = 0;
    uint64_t failures = 0;
};

struct LoadTiming {
    uint64_t cold_ns = 0;
    uint64_t warm_ns = 0;
    size_t cold_cache_before = 0;
    size_t cold_cache_after = 0;
    size_t warm_cache_before = 0;
    size_t warm_cache_after = 0;
};

struct QueryFixture {
    qiqi::WubiEngine engine;
    qiqi::QiQiConfig config;
    std::filesystem::path data_path;
    explicit QueryFixture(
        const std::filesystem::path&
            data,
        bool metrics)
        : data_path(data) {
        if (metrics) {
            engine.SetMetricContext(1);
        }
        config.primary_dict =
            qiqi::PrimaryDict::Jidian;
        config.enable_jidian_extra =
            true;
        config.output_conversion =
            qiqi::OutputConversion::
                TraditionalToSimplified;
        config.enable_code_completion =
            true;
        Require(
            engine.ApplyConfig(config) ==
                S_OK,
            "Could not apply benchmark configuration");
        qiqi::KeyProcessResult conversion;
        Require(
            engine.SetOutputConversion(
                config.output_conversion,
                conversion,
                data / L"conv.idx") ==
                S_OK,
            "Could not load benchmark conversion index");
        const auto loaded =
            engine
                .LoadConfiguredPrimaryDictionaries(
                    config,
                    data,
                    false);
        Require(
            SUCCEEDED(loaded.hr) &&
                loaded.loaded_count ==
                    2,
            "Could not load benchmark dictionaries");
        Require(
            engine.SetZPinyinLookup(
                true,
                data / L"pinyin.idx") ==
                S_OK,
            "Could not load benchmark pinyin index");
    }
};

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

void
ObserveStats(
    const qiqi::WubiEngine& engine,
    size_t count,
    Durations& durations) {
    const auto& stats =
        engine.LastQueryStats();
    durations.candidates +=
        count;
    durations.work_items +=
        stats.scanned_entries;
    durations.cache_hits +=
        stats.mapped_dictionary_hits;
    if (stats.truncation !=
        qiqi::CandidateTruncationReason::
            None) {
        ++durations.truncations;
    }
}

enum class Workload {
    Exact,
    Completion,
    Wildcard,
    ReverseLookup,
    MultiFilter,
};

constexpr std::string_view
WorkloadName(
    Workload workload) noexcept {
    switch (workload) {
    case Workload::Exact:
        return "exact";
    case Workload::Completion:
        return "completion";
    case Workload::Wildcard:
        return "wildcard";
    case Workload::ReverseLookup:
        return "reverse_lookup";
    case Workload::MultiFilter:
        return "multi_filter";
    }
    return "unknown";
}

size_t
RunWorkload(
    QueryFixture& fixture,
    Workload workload) {
    auto& engine = fixture.engine;
    size_t candidate_count = 0;
    switch (workload) {
    case Workload::Exact:
        candidate_count =
            engine.LookupCandidates(
                L"aaaa")
                .size();
        break;
    case Workload::Completion:
        candidate_count =
            engine.LookupCandidates(
                L"a")
                .size();
        break;
    case Workload::Wildcard:
        candidate_count =
            engine.LookupCandidates(
                L"xzz")
                .size();
        break;
    case Workload::ReverseLookup: {
        engine.Reset();
        for (const uint32_t key :
             {'Z', 'N', 'I'}) {
            const auto result =
                engine.ProcessKey(key);
            if (result.action ==
                qiqi::KeyActionType::
                    PassThrough) {
                return 0;
            }
        }
        candidate_count =
            engine.AllCandidates().size();
        break;
    }
    case Workload::MultiFilter: {
        qiqi::KeyProcessResult update;
        Require(
            engine.SetCandidateFilters(
                true,
                true,
                update,
                fixture.data_path /
                    L"full.idx") == S_OK,
            "Could not enable single-character benchmark filter");
        candidate_count =
            engine.LookupCandidates(
                L"aaaa")
                .size();
        Require(
            engine.SetCandidateFilters(
                false,
                false,
                update) == S_OK,
            "Could not restore benchmark filters");
        break;
    }
    }
    return candidate_count;
}

Durations
MeasureWorkload(
    const std::filesystem::path&
        data,
    Workload workload,
    bool metrics) {
    QueryFixture fixture(data, metrics);
    Durations output;
    output.values.reserve(kSamples);
    for (size_t iteration = 0;
         iteration <
             kWarmup + kSamples;
         ++iteration) {
        const auto start = Clock::now();
        const size_t candidates =
            RunWorkload(
                fixture, workload);
        const auto end = Clock::now();
        if (candidates == 0) {
            ++output.failures;
            continue;
        }
        if (iteration >= kWarmup) {
            output.values.push_back(
                Nanoseconds(
                    start, end));
        }
        ObserveStats(
            fixture.engine,
            candidates,
            output);
    }
    return output;
}

Json
TimingJson(
    const Durations& durations,
    bool work_captured) {
    Require(
        durations.values.size() ==
            kSamples,
        "Incomplete benchmark sample set");
    auto values = durations.values;
    std::ranges::sort(values);
    const auto percentile =
        [&](size_t percent) {
            const size_t rank =
                (values.size() *
                         percent +
                     99) /
                    100;
            return gsl::at(
                values, rank - 1);
        };
    return Json{
        {"samples",
         durations.values.size()},
        {"warmup", kWarmup},
        {"failures",
         durations.failures},
        {"candidates_total",
         durations.candidates},
        {"work_items_total",
         work_captured
             ? Json(
                   durations
                       .work_items)
             : Json(nullptr)},
        {"cache_hits_total",
         work_captured
             ? Json(
                   durations
                       .cache_hits)
             : Json(nullptr)},
        {"candidate_limit_truncations",
         work_captured
             ? Json(
                   durations
                       .truncations)
             : Json(nullptr)},
        {"p50_ns", percentile(50)},
        {"p95_ns", percentile(95)},
        {"p99_ns", percentile(99)},
        {"maximum_ns",
         values.back()},
    };
}

std::map<Workload, Durations>
MeasureAllWorkloads(
    const std::filesystem::path&
        data,
    bool metrics) {
    std::map<Workload, Durations>
        output;
    for (const auto workload :
         {
             Workload::Exact,
             Workload::Completion,
             Workload::Wildcard,
             Workload::ReverseLookup,
             Workload::MultiFilter,
         }) {
        output.emplace(
            workload,
            MeasureWorkload(
                data,
                workload,
                metrics));
    }
    return output;
}

LoadTiming
MeasureLoads(
    const std::filesystem::path&
        data) {
    qiqi::WubiMappedDict::
        ClearProcessCache();
    LoadTiming output;
    output.cold_cache_before =
        qiqi::WubiMappedDict::
            ProcessCacheSize();
    const auto cold_start =
        Clock::now();
    {
        QueryFixture cold(data, false);
        std::ignore = cold;
    }
    const auto cold_end =
        Clock::now();
    output.cold_ns =
        Nanoseconds(
            cold_start,
            cold_end);
    output.cold_cache_after =
        qiqi::WubiMappedDict::
            ProcessCacheSize();
    output.warm_cache_before =
        output.cold_cache_after;
    const auto warm_start =
        Clock::now();
    {
        QueryFixture warm(data, false);
        std::ignore = warm;
    }
    const auto warm_end =
        Clock::now();
    output.warm_ns =
        Nanoseconds(
            warm_start,
            warm_end);
    output.warm_cache_after =
        qiqi::WubiMappedDict::
            ProcessCacheSize();
    Require(
        output.cold_cache_before ==
                0 &&
            output.cold_cache_after >=
                2 &&
            output.warm_cache_before ==
                output
                    .cold_cache_after,
        "Query benchmark process-cache conditions are invalid");
    return output;
}

struct MetricsRun {
    std::filesystem::path data;
    std::map<Workload, Durations>
        timings;
    uint64_t candidate_events = 0;
    uint64_t failures = 0;
    uint64_t incomplete = 0;
    uint64_t candidate_limit = 0;
    std::array<uint64_t, 10> modes{};
};

thread_local MetricsRun*
    current_metrics_run = nullptr;

void
ExerciseMetricsQueries() {
    Require(
        current_metrics_run !=
            nullptr,
        "Missing metrics benchmark state");
    current_metrics_run->timings =
        MeasureAllWorkloads(
            current_metrics_run->data,
            true);
}

ULONG
ObserveMetric(
    EVENT_RECORD& record) {
    qiqi::monitor::MetricRecord decoded;
    const ULONG error =
        qiqi::monitor::DecodeMetricEvent(
            record,
            1,
            decoded);
    if (error != ERROR_SUCCESS) {
        return error;
    }
    const auto* event =
        std::get_if<
            qiqi::metrics::Event>(
            &decoded.payload);
    if (!event) {
        return ERROR_SUCCESS;
    }
    Require(
        current_metrics_run !=
            nullptr,
        "Missing metrics observer state");
    if (event->metric !=
        qiqi::metrics::Metric::
            CandidateQuery) {
        return ERROR_SUCCESS;
    }
    ++current_metrics_run
        ->candidate_events;
    ++gsl::at(
        current_metrics_run->modes,
        std::to_underlying(
            event->mode));
    if (event->outcome ==
        qiqi::metrics::Outcome::
            Failure) {
        ++current_metrics_run
            ->failures;
    }
    if (event->outcome ==
            qiqi::metrics::Outcome::
                Incomplete ||
        event->outcome ==
            qiqi::metrics::Outcome::
                Unspecified) {
        ++current_metrics_run
            ->incomplete;
    }
    if (event->work.truncation ==
        qiqi::metrics::TruncationReason::
            CandidateLimit) {
        ++current_metrics_run
            ->candidate_limit;
    }
    Require(
        event->phase ==
                qiqi::metrics::Phase::
                    Complete &&
            event->duration_ns
                .has_value(),
        "Candidate query metric was not complete");
    return ERROR_SUCCESS;
}

Json
InputManifest(
    const std::filesystem::path&
        data) {
    Json inputs = Json::array();
    for (const auto name :
         kInputFiles) {
        const auto path =
            data /
            std::filesystem::path(name);
        inputs.push_back(
            Json{
                {"name",
                 qiqi::WideToUtf8(
                     name)},
                {"size",
                 std::filesystem::
                     file_size(path)},
                {"sha256", Sha256(path)},
            });
    }
    return inputs;
}

Json
LoadJson(
    const LoadTiming& load) {
    return Json{
        {"condition",
         "same-process dictionary map cache"},
        {"cold_ns", load.cold_ns},
        {"warm_ns", load.warm_ns},
        {"cold_cache_before",
         load.cold_cache_before},
        {"cold_cache_after",
         load.cold_cache_after},
        {"warm_cache_before",
         load.warm_cache_before},
        {"warm_cache_after",
         load.warm_cache_after},
    };
}

int
Run(
    const std::filesystem::path&
        data_dir,
    const std::optional<
        std::filesystem::path>&
        report_path) {
    Require(
        std::filesystem::
            is_directory(data_dir),
        "Query benchmark data directory does not exist");
    ScopedDirectory isolated(
        TemporaryDirectory(
            "qiqi-query-benchmark"));
    CopyInputs(
        data_dir,
        isolated.Path());
    qiqi::WubiMappedDict::
        ClearProcessCache();
    MetricsRun metrics;
    metrics.data = isolated.Path();
    current_metrics_run = &metrics;
    const auto reset_metrics_run =
        gsl::finally(
            []() noexcept {
                current_metrics_run =
                    nullptr;
            });
    const int metrics_result =
        qiqi::test::RunMetricsEtwTest(
            &ObserveMetric,
            &ExerciseMetricsQueries);
    Require(
        metrics_result == 0,
        "Metrics-enabled query benchmark capture failed");
    Require(
        metrics.failures == 0 &&
            metrics.incomplete == 0,
        "Metrics-enabled query benchmark contained failed or incomplete samples");
    const uint64_t expected_events =
        (kSamples + kWarmup) *
            7;
    Require(
        metrics.candidate_events ==
            expected_events,
        "Unexpected CandidateQuery metric count: " +
            std::to_string(
                metrics
                    .candidate_events) +
            ", expected " +
            std::to_string(
                expected_events));
    Require(
        gsl::at(
            metrics.modes,
            std::to_underlying(
                qiqi::metrics::Mode::
                    Exact)) > 0 &&
            gsl::at(
                metrics.modes,
                std::to_underlying(
                    qiqi::metrics::Mode::
                        Completion)) >
                0 &&
            gsl::at(
                metrics.modes,
                std::to_underlying(
                    qiqi::metrics::Mode::
                        Wildcard)) > 0 &&
            gsl::at(
                metrics.modes,
                std::to_underlying(
                    qiqi::metrics::Mode::
                        ReverseLookup)) >
                0 &&
            gsl::at(
                metrics.modes,
                std::to_underlying(
                    qiqi::metrics::Mode::
                        MultiFilter)) >
                0,
        "One or more query metric modes were not observed");

    qiqi::WubiMappedDict::
        ClearProcessCache();
    const auto off =
        MeasureAllWorkloads(
            isolated.Path(),
            false);
    const auto load =
        MeasureLoads(
            isolated.Path());
    Json profiles = Json::object();
    double p95_delta_ratio = 0.0;
    for (const auto& [workload,
                      values] :
         metrics.timings) {
        const auto off_it =
            off.find(workload);
        Require(
            off_it != off.end(),
            "Missing metrics-off workload");
        const auto off_values =
            off_it->second.values;
        const auto on_values =
            values.values;
        Require(
            off_values.size() ==
                    kSamples &&
                on_values.size() ==
                    kSamples,
            "Query benchmark sample count mismatch");
        auto off_sorted =
            off_values;
        auto on_sorted =
            on_values;
        std::ranges::sort(off_sorted);
        std::ranges::sort(on_sorted);
        const size_t p95_index =
            (kSamples * 95 + 99) /
                100 -
            1;
        const double ratio =
            gsl::at(
                off_sorted,
                p95_index) != 0
                ? static_cast<double>(
                      gsl::at(
                          on_sorted,
                          p95_index)) /
                      static_cast<double>(
                          gsl::at(
                              off_sorted,
                              p95_index))
                : 0.0;
        p95_delta_ratio =
            std::max(
                p95_delta_ratio,
                ratio);
        profiles[WorkloadName(
            workload)] = Json{
            {"metrics_off",
             TimingJson(
                 off_it->second,
                 false)},
            {"metrics_on",
             TimingJson(
                 values,
                 true)},
            {"p95_ratio", ratio},
        };
    }
    const Json report{
        {"format",
         "qiqiime.input-query-benchmark"},
        {"schema", kSchema},
        {"version",
         qiqi::version::
             kFullVersion},
        {"architecture",
         qiqi::version::kArch},
        {"samples_per_mode",
         kSamples},
        {"warmup_per_mode",
         kWarmup},
        {"inputs",
         InputManifest(data_dir)},
        {"load", LoadJson(load)},
        {"profiles", profiles},
        {"metrics",
         Json{
             {"candidate_events",
              metrics
                  .candidate_events},
             {"failures",
              metrics.failures},
             {"incomplete",
              metrics.incomplete},
             {"candidate_limit_truncations",
              metrics
                  .candidate_limit},
             {"maximum_p95_ratio",
              p95_delta_ratio},
         }},
        {"acceptance_complete",
         false},
        {"privacy",
         Json{
             {"contains_input_codes",
              false},
             {"contains_candidates",
              false},
             {"contains_paths",
              false},
         }},
    };
    const std::string serialized =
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
            qiqi::WriteFileAtomicallyResult(
                *report_path,
                std::span<
                    const uint8_t>(
                    reinterpret_cast<
                        const uint8_t*>(
                        serialized
                            .data()),
                    serialized.size()));
        Require(
            written == S_OK,
            "Could not write query benchmark report " +
                report_path->string() +
                " (hr=" +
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
    try {
        const std::span args(
            argv,
            gsl::narrow_cast<size_t>(
                argc));
        if ((argc != 3 &&
             argc != 5) ||
            std::wstring_view(
                gsl::at(args, 1)) !=
                L"--check") {
            std::cerr
                << "Usage: qiqi_query_benchmark_test --check <data-dir> [--report <output.json>]\n";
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
                    << "Usage: qiqi_query_benchmark_test --check <data-dir> [--report <output.json>]\n";
                return 2;
            }
            report_path =
                std::filesystem::path(
                    gsl::at(args, 4));
        }
        return Run(
            std::filesystem::path(
                gsl::at(args, 2)),
            report_path);
    } catch (const std::exception&
                 error) {
        std::cerr
            << "[FAIL] Query benchmark failed: "
            << error.what()
            << '\n';
        return 1;
    }
}
