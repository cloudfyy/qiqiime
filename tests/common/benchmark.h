// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/platform/fileutil.h"
#include "common/version.h"
#include "ime/testutil.h"

#include <gsl/gsl>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace qiqi::test::benchmark {

using Json = nlohmann::ordered_json;
using Clock = std::chrono::steady_clock;

inline void Require(bool condition, std::string_view operation) {
    if (!condition) throw std::runtime_error(std::string(operation));
}

inline void CheckResult(HRESULT result, std::string_view operation) {
    if (FAILED(result)) {
        throw std::runtime_error(std::format("{} (HRESULT=0x{:08X})",
            operation, gsl::narrow_cast<uint32_t>(result)));
    }
}

struct Profile {
    bool check = true;
    size_t warmup = 2;
    size_t samples = 16;
    size_t rounds = 1;
};

struct Options {
    Profile profile;
    std::filesystem::path report;
};

inline Options ParseOptions(int argc, wchar_t* argv[]) {
    Require(argc == 4, "Usage: benchmark --check|--benchmark --report FILE");
    const std::span args(argv, gsl::narrow_cast<size_t>(argc));
    const std::wstring_view mode(gsl::at(args, 1));
    Require(mode == L"--check" || mode == L"--benchmark", "Unknown benchmark profile");
    Require(std::wstring_view(gsl::at(args, 2)) == L"--report", "Missing benchmark report option");
    Options result;
    if (mode == L"--benchmark") result.profile = {false, 10, 120, 3};
    result.report = gsl::at(args, 3);
    Require(!result.report.empty(), "Empty benchmark report path");
    return result;
}

inline uint64_t Nanoseconds(Clock::time_point start, Clock::time_point end) noexcept {
    return gsl::narrow_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
}

inline uint64_t NearestRank(std::span<const uint64_t> sorted, size_t percent) {
    Require(!sorted.empty() && percent >= 1 && percent <= 100, "Invalid percentile input");
    const size_t rank = sorted.size() / 100 * percent + (sorted.size() % 100 * percent + 99) / 100;
    return gsl::at(sorted, rank - 1);
}

inline Json Distribution(std::span<const uint64_t> values) {
    Require(!values.empty(), "No benchmark samples");
    std::vector<uint64_t> sorted(values.begin(), values.end());
    std::ranges::sort(sorted);
    return {{"samples", sorted.size()}, {"p50", NearestRank(sorted, 50)},
        {"p95", NearestRank(sorted, 95)}, {"p99", NearestRank(sorted, 99)}, {"max", sorted.back()}};
}

inline void CheckStatistics() {
    std::vector<uint64_t> values;
    for (uint64_t value = 1; value <= 120; ++value) values.push_back(value);
    const auto stats = Distribution(values);
    Require(stats.at("p50") == 60 && stats.at("p95") == 114 &&
        stats.at("p99") == 119 && stats.at("max") == 120, "Nearest-rank calculation failed");
    bool rejected = false;
    try { std::ignore = NearestRank({}, 50); }
    catch (const std::runtime_error&) { rejected = true; }
    Require(rejected, "Empty percentile input was not rejected");
}

inline Json Environment() {
    SYSTEM_INFO system{};
    ::GetNativeSystemInfo(&system);
    using VersionFunction = LONG(WINAPI*)(OSVERSIONINFOW*);
    const HMODULE native_module = ::GetModuleHandleW(L"ntdll.dll");
    if (!native_module) CheckResult(LastErrorToHResult(), "Get native version module");
    const auto version_function = reinterpret_cast<VersionFunction>(
        ::GetProcAddress(native_module, "RtlGetVersion"));
    if (!version_function) CheckResult(LastErrorToHResult(), "Resolve RtlGetVersion");
    OSVERSIONINFOW os{};
    os.dwOSVersionInfoSize = sizeof(os);
    const LONG status = version_function(&os);
    CheckResult(status < 0 ? HRESULT_FROM_NT(status) : S_OK, "RtlGetVersion");
    FILETIME recorded{};
    ::GetSystemTimePreciseAsFileTime(&recorded);
    const uint64_t recorded_utc = (gsl::narrow_cast<uint64_t>(recorded.dwHighDateTime) << 32) |
        recorded.dwLowDateTime;
    return {{"os", "Windows"}, {"windows_build", os.dwBuildNumber},
        {"recorded_filetime_utc", recorded_utc},
        {"architecture", version::kArch}, {"base_build_version", version::kFullVersion},
        {"executable_sha256", Sha256File(GetModuleFilePath(nullptr))}, {"compiler_msvc", _MSC_FULL_VER},
        {"logical_processors", system.dwNumberOfProcessors}, {"processor_level", system.wProcessorLevel},
        {"clock", "steady_clock"}, {"debugger_present", ::IsDebuggerPresent() != FALSE},
        {"shared_environment", true}, {"timing_gate", false}};
}

inline Json Report(std::string_view kind, const Profile& profile) {
    return {{"schema", 1}, {"kind", kind}, {"profile", profile.check ? "check" : "benchmark"},
        {"environment", Environment()}, {"percentile_method", "nearest-rank over all timed samples"},
        {"warmup_per_round", profile.warmup}, {"samples_per_round", profile.samples},
        {"rounds", profile.rounds}, {"cases", Json::array()}};
}

inline void WriteReport(const std::filesystem::path& path, const Json& report) {
    if (!path.parent_path().empty()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        CheckResult(HRESULT_FROM_WIN32(error.value()), "Create benchmark report directory");
    }
    const std::string text = report.dump(2) + "\n";
    CheckResult(WriteFileAtomicallyResult(path,
        {reinterpret_cast<const uint8_t*>(text.data()), text.size()}), "Write benchmark report");
}

inline std::string SyntheticDictionary(size_t records, size_t word_chars) {
    Require(records > 0 && records <= 25 * 25 * 25 * 25 && word_chars >= 16,
        "Invalid synthetic dictionary shape");
    std::string text;
    for (size_t index = 0; index < records; ++index) {
        size_t code = index;
        std::string packed(4, 'a');
        for (size_t digit = 0; digit < packed.size(); ++digit) {
            gsl::at(packed, packed.size() - digit - 1) = gsl::narrow_cast<char>('a' + code % 25);
            code /= 25;
        }
        std::string word = std::format("{}{:06}", index % 2 == 0 ? "match-" : "other-", index);
        word.resize(word_chars, 'x');
        text += packed + " " + word + "\n";
    }
    return text;
}

template <typename Prepare, typename Action, typename Inspect>
Json Measure(std::string_view id, const Profile& profile, Prepare prepare, Action action, Inspect inspect) {
    std::fprintf(stderr, "[MEASURE] %.*s\n", gsl::narrow_cast<int>(id.size()), id.data());
    std::fflush(stderr);
    std::vector<uint64_t> samples;
    samples.reserve(profile.samples * profile.rounds);
    Json observation;
    for (size_t round = 0; round < profile.rounds; ++round) {
        for (size_t sample = 0; sample < profile.samples + profile.warmup; ++sample) {
            prepare();
            const auto start = Clock::now();
            action();
            const auto end = Clock::now();
            observation = inspect();
            if (sample >= profile.warmup) samples.push_back(Nanoseconds(start, end));
        }
    }
    std::fprintf(stderr, "[MEASURE-END] %.*s\n", gsl::narrow_cast<int>(id.size()), id.data());
    std::fflush(stderr);
    return {{"id", id}, {"latency_ns", Distribution(samples)}, {"observation_per_sample", observation},
        {"failures", 0}};
}

} // namespace qiqi::test::benchmark
