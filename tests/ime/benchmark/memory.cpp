// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/allocations.h"
#include "common/benchmark.h"
#include "common/configfixture.h"
#include "common/etw.h"
#include "common/platform/datapath.h"
#include "ime/comp/edit.h"
#include "ime/svc/service.h"
#include "ime/tsf/mocks.h"
#include "tools/logmonitor/collector.h"

#include <imm.h>
#include <psapi.h>
#include <array>
#include <cstddef>
#include <cstdio>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <thread>
#include <utility>

namespace qiqi {
struct QiQiTextServiceBenchmarkAccess {
    struct State {
        bool active = false;
        bool activating = false;
        bool deactivating = false;
        bool profile_deactivated = false;
        bool resetting = false;
        bool preparing_context = false;
        bool has_context = false;
        bool same_context = false;
        bool chinese_mode = false;
        bool composing = false;
        bool should_eat = false;
        bool password_mode = false;
        uint32_t block_reason = 0;
    };

    static State Read(const QiQiTextService& service, const ITfContext* context,
        uint32_t key, bool shift, bool ctrl, bool alt, bool caps) noexcept {
        return {
            .active = service.composition_lifecycle_.IsActive(),
            .activating = service.activating_,
            .deactivating = service.deactivating_,
            .profile_deactivated = service.profile_deactivated_,
            .resetting = service.composition_lifecycle_.IsResettingContext(),
            .preparing_context = service.preparing_input_context_ != nullptr,
            .has_context = service.composition_lifecycle_.Context() != nullptr,
            .same_context = context == service.composition_lifecycle_.Context().Get(),
            .chinese_mode = service.engine_.IsChineseMode(),
            .composing = service.engine_.IsComposing(),
            .should_eat = service.engine_.ShouldEatKey(key, shift, ctrl, alt, caps),
            .password_mode = service.password_previous_chinese_.has_value(),
            .block_reason = gsl::narrow_cast<uint32_t>(
                std::to_underlying(service.GetInputBlockReason()))};
    }
};
} // namespace qiqi

namespace {
using namespace qiqi;
namespace bench = qiqi::test::benchmark;
namespace allocation = qiqi::test::allocations;
using bench::CheckResult;
using bench::Json;
using bench::Require;
using qiqi::test::MockEditSessionQueue;
using qiqi::test::MockTfContext;
using qiqi::test::MockTfThreadMgr;

struct MemoryUse {
    uint64_t private_bytes;
    uint64_t working_set;
};

struct SyntheticKeyboardState {
    bool shift_down = false;
    bool control_down = false;
    bool menu_down = false;
    bool caps_lock_on = false;
};

SyntheticKeyboardState ReadSyntheticKeyboardState() noexcept {
    const auto down = [](int key) noexcept {
        return (::GetKeyState(key) & 0x8000) != 0;
    };
    return {
        .shift_down = down(VK_SHIFT),
        .control_down = down(VK_CONTROL),
        .menu_down = down(VK_MENU),
        .caps_lock_on = (::GetKeyState(VK_CAPITAL) & 1) != 0,
    };
}

MemoryUse ReadMemory() {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    if (!::GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
            sizeof(memory))) {
        CheckResult(LastErrorToHResult(), "Read benchmark process memory");
    }
    return {gsl::narrow_cast<uint64_t>(memory.PrivateUsage),
        gsl::narrow_cast<uint64_t>(memory.WorkingSetSize)};
}

Json MemoryJson(MemoryUse memory) {
    return {{"private_bytes", memory.private_bytes}, {"working_set_bytes", memory.working_set}};
}

struct Samples {
    std::vector<uint64_t> time;
    std::vector<uint64_t> allocations;
    std::vector<uint64_t> bytes;

    explicit Samples(size_t count) {
        time.reserve(count);
        allocations.reserve(count);
        bytes.reserve(count);
    }
    void Add(bench::Clock::time_point start, bench::Clock::time_point end,
        allocation::Snapshot before, allocation::Snapshot after) {
        time.push_back(bench::Nanoseconds(start, end));
        allocations.push_back(after.count - before.count);
        bytes.push_back(after.bytes - before.bytes);
        Require(after.failures == before.failures, "An allocation failed during measurement");
    }
    Json Report(bool recording) const {
        return {{"latency_ns", bench::Distribution(time)},
            {"allocation_count", recording ? bench::Distribution(allocations) : Json(nullptr)},
            {"allocated_bytes", recording ? bench::Distribution(bytes) : Json(nullptr)}};
    }
};

HRESULT IgnoreStandaloneNotification(REFGUID compartment) noexcept {
    return compartment == kGuidCompartmentConfigVersion ? S_OK : E_INVALIDARG;
}

#pragma warning(push)
#pragma warning(disable : 26409) // Replacement-allocation ABI probes must call new/delete directly.
struct RawDelete {
    void operator()(void* value) const noexcept { ::operator delete(value); }
};
struct AlignedDelete {
    void operator()(void* value) const noexcept { ::operator delete(value, std::align_val_t{64}); }
};

void CheckAllocationCounter() {
    if (!allocation::Instrumented()) return;
    const bool previous = allocation::SetRecording(true);
    const auto restore = gsl::finally([previous]() noexcept { allocation::SetRecording(previous); });
    const auto before = allocation::Read();
    {
        std::unique_ptr<void, RawDelete> ordinary(::operator new(257));
        std::unique_ptr<void, AlignedDelete> aligned(::operator new(513, std::align_val_t{64}));
        Require(reinterpret_cast<uintptr_t>(ordinary.get()) % alignof(std::max_align_t) == 0 &&
            reinterpret_cast<uintptr_t>(aligned.get()) % 64 == 0, "Probe allocation alignment is invalid");
        const auto after = allocation::Read();
        Require(ordinary && after.count - before.count == 2 && after.bytes - before.bytes == 770 &&
            after.live_bytes - before.live_bytes == 770, "Allocation counter lost requested bytes/counts");
        allocation::SetRecording(false);
        std::jthread release([ordinary = std::move(ordinary), aligned = std::move(aligned)]() mutable {
            ordinary.reset();
            aligned.reset();
        });
    }
    Require(allocation::Read().live_bytes == before.live_bytes, "Allocation counter lost frees");
    const auto failures_before = allocation::Read().failures;
#pragma warning(suppress : 26414) // Retain RAII if the failure-path ABI probe unexpectedly succeeds.
    const std::unique_ptr<void, RawDelete> rejected(
        ::operator new((std::numeric_limits<size_t>::max)(), std::nothrow));
    Require(!rejected && allocation::Read().failures == failures_before + 1,
        "Allocation overflow was not reported through the nothrow contract/counter");
}
#pragma warning(pop)

void Configure(const std::filesystem::path& dictionary) {
    QiQiConfig config;
    config.primary_dict = PrimaryDict::Custom;
    config.primary_dict_path = dictionary.wstring();
    config.enable_jidian_extra = false;
    config.output_conversion = OutputConversion::Off;
    config.show_status_bar = false;
    config.auto_commit_4code = false;
    config.push_commit_5th = false;
    config.dynamic_phrase_freq = false;
    config.enable_key_sound = false;
    config.default_chinese_mode = true;
    CheckResult(SaveConfigToRegistryResult(config), "Configure isolated input benchmark");
}

Json RunInput(const bench::Profile& profile, const std::filesystem::path& dictionary,
    bool delayed, bool recording) {
    std::fprintf(stderr, "[MEASURE] input.%s counter=%d\n", delayed ? "delayed" : "normal", recording ? 1 : 0);
    std::fflush(stderr);
    const size_t cycles = profile.check ? 64 : 512;
    const size_t keys = cycles * 2;
    Samples key_samples(keys);
    Samples edit_samples(keys);
    std::vector<uint64_t> queue_delay;
    queue_delay.reserve(keys);
    std::vector<bench::Clock::time_point> enqueue_times;
    enqueue_times.reserve(keys);
    uint64_t pending_peak = 0;
    uint64_t retained_peak = 0;
    uint64_t live_after_enqueue = 0;
    uint64_t live_after_drain = 0;
    size_t requeues = 0;
    MemoryUse before_memory{};
    MemoryUse queued_memory{};
    MemoryUse drained_memory{};
    const uint64_t entry_live = allocation::Read().live_bytes;
    const auto objects_before = g_com_object_count.load();
    {
        Configure(dictionary);
        const auto queue = std::make_shared<MockEditSessionQueue>();
        const auto context = MakeComObject<MockTfContext>(queue);
        const auto manager = MakeComObject<MockTfThreadMgr>();
        const auto service = MakeComObject<QiQiTextService>(g_dll_instance);
        CheckResult(service->ActivateEx(manager.Get(), 1, TF_TMAE_UIELEMENTENABLEDONLY), "Activate mock input host");
        const auto deactivate = gsl::finally([&]() noexcept {
            const HRESULT result = service->Deactivate();
            if (FAILED(result)) std::fprintf(stderr, "[FAIL] Benchmark deactivation HRESULT=0x%08lX\n",
                gsl::narrow_cast<unsigned long>(result));
            QIQI_TEST_CHECK_CLEANUP(SUCCEEDED(result));
        });
        qiqi::test::ScopedKeyboardState keyboard;
        bool warming = true;
        const auto clear_keyboard = [&] {
            Require(keyboard.Clear(), "Clear benchmark thread key state");
            const auto state = ReadSyntheticKeyboardState();
            if (state.shift_down || state.control_down || state.menu_down || state.caps_lock_on) {
                throw std::runtime_error(std::format(
                    "Clean keyboard state was not observed on the benchmark thread "
                    "(shift={},ctrl={},alt={},caps={})",
                    state.shift_down, state.control_down, state.menu_down, state.caps_lock_on));
            }
            return state;
        };
        const auto send_key = [&](UINT key, const SyntheticKeyboardState& keyboard_before,
            const QiQiTextServiceBenchmarkAccess::State& service_before) {
            BOOL eaten = FALSE;
            CheckResult(service->OnKeyDown(context.Get(), key, 0, &eaten), "Benchmark key callback");
            if (eaten == FALSE) {
                const auto facts = ReadFastContextFacts(context.Get(), InputScopeClassification::Unknown,
                    []() noexcept { return true; });
                const auto keyboard_after = ReadSyntheticKeyboardState();
                const auto service_after = QiQiTextServiceBenchmarkAccess::Read(
                    *service.Get(), context.Get(), key, false, false, false, false);
                throw std::runtime_error(std::format(
                    "Synthetic {} was not handled (warmup={}, sample={}, pending={}, context_blocked={}, "
                    "query_error={}, stage={}, HRESULT=0x{:08X}, "
                    "key_before={{shift={},ctrl={},alt={},caps={}}}, "
                    "key_after={{shift={},ctrl={},alt={},caps={}}}, "
                    "service_before={{block={},active={},activating={},deactivating={},profile_deactivated={},"
                    "resetting={},preparing={},has_context={},same_context={},chinese={},composing={},"
                    "should_eat={},password={}}}, "
                    "service_after={{block={},active={},activating={},deactivating={},profile_deactivated={},"
                    "resetting={},preparing={},has_context={},same_context={},chinese={},composing={},"
                    "should_eat={},password={}}})",
                    key == UINT{'A'} ? "query" : "cancel", warming, key_samples.time.size(),
                    queue->PendingCount(), facts.IsBlocked(), facts.has_query_error,
                    gsl::narrow_cast<uint32_t>(facts.stage), gsl::narrow_cast<uint32_t>(facts.error_hr),
                    keyboard_before.shift_down, keyboard_before.control_down, keyboard_before.menu_down,
                    keyboard_before.caps_lock_on, keyboard_after.shift_down, keyboard_after.control_down,
                    keyboard_after.menu_down, keyboard_after.caps_lock_on,
                    service_before.block_reason, service_before.active, service_before.activating,
                    service_before.deactivating, service_before.profile_deactivated, service_before.resetting,
                    service_before.preparing_context, service_before.has_context, service_before.same_context,
                    service_before.chinese_mode, service_before.composing, service_before.should_eat,
                    service_before.password_mode, service_after.block_reason, service_after.active,
                    service_after.activating, service_after.deactivating, service_after.profile_deactivated,
                    service_after.resetting, service_after.preparing_context, service_after.has_context,
                    service_after.same_context, service_after.chinese_mode, service_after.composing,
                    service_after.should_eat, service_after.password_mode));
            }
        };
        for (size_t warmup = 0; warmup < profile.warmup; ++warmup) {
            for (const UINT key : {UINT{'A'}, UINT{VK_ESCAPE}}) {
                const auto keyboard_state = clear_keyboard();
                const auto service_state = QiQiTextServiceBenchmarkAccess::Read(
                    *service.Get(), context.Get(), key, false, false, false, false);
                send_key(key, keyboard_state, service_state);
                Require(queue->PendingCount() == 1, "Warmup request count mismatch");
                CheckResult(queue->RunNext(), "Warmup edit session");
            }
        }
        warming = false;
        Require(queue->PendingCount() == 0 && context->range_->text_.empty(), "Warmup did not drain");
        const auto writes_before = context->range_->set_text_calls_;
        before_memory = ReadMemory();
        const auto live_before = allocation::Read().live_bytes;
        const bool previous = allocation::SetRecording(recording);
        const auto restore_recording = gsl::finally([previous]() noexcept { allocation::SetRecording(previous); });
        const auto run_edit = [&](bench::Clock::time_point queued_at) {
            const size_t pending_before = queue->PendingCount();
            allocation::ResetPeak();
            const auto before = allocation::Read();
            const auto start = bench::Clock::now();
            CheckResult(queue->RunNext(), "Measured edit session");
            const auto end = bench::Clock::now();
            const auto after = allocation::Read();
            edit_samples.Add(start, end, before, after);
            queue_delay.push_back(bench::Nanoseconds(queued_at, start));
            retained_peak = std::max(retained_peak, after.peak_bytes - live_before);
            if (queue->PendingCount() + 1 > pending_before) {
                requeues += queue->PendingCount() + 1 - pending_before;
            }
        };
        for (size_t cycle = 0; cycle < cycles; ++cycle) {
            for (const UINT key : {UINT{'A'}, UINT{VK_ESCAPE}}) {
                const auto keyboard_state = clear_keyboard();
                const auto service_state = QiQiTextServiceBenchmarkAccess::Read(
                    *service.Get(), context.Get(), key, false, false, false, false);
                allocation::ResetPeak();
                const auto before = allocation::Read();
                const auto start = bench::Clock::now();
                send_key(key, keyboard_state, service_state);
                const auto end = bench::Clock::now();
                const auto after = allocation::Read();
                key_samples.Add(start, end, before, after);
                enqueue_times.push_back(end);
                pending_peak = std::max(pending_peak, gsl::narrow_cast<uint64_t>(queue->PendingCount()));
                retained_peak = std::max(retained_peak, after.peak_bytes - live_before);
                if (!delayed) {
                    Require(queue->PendingCount() == 1, "Normal host request count mismatch");
                    run_edit(end);
                }
            }
        }
        allocation::SetRecording(false);
        live_after_enqueue = allocation::Read().live_bytes;
        queued_memory = ReadMemory();
        allocation::SetRecording(recording);
        if (delayed) {
            Require(queue->PendingCount() == keys, "Delayed host request count mismatch");
            for (size_t index = 0; index < keys; ++index) run_edit(gsl::at(enqueue_times, index));
        }
        allocation::SetRecording(false);
        Require(queue->PendingCount() == 0 && requeues == 0 &&
            context->range_->text_.empty() && context->range_->set_text_calls_ == writes_before + keys,
            "Input benchmark lost edits or left an unexpected queue/composition");
        live_after_drain = allocation::Read().live_bytes;
        drained_memory = ReadMemory();
    }
    const auto final_live = allocation::Read().live_bytes;
    const auto final_memory = ReadMemory();
    Require(g_com_object_count.load() == objects_before, "Input benchmark retained COM objects");
    Require(final_live == entry_live, "Input benchmark retained tracked C++ allocations after teardown");
    Require(key_samples.time.size() == keys && edit_samples.time.size() == keys,
        "Missing input benchmark samples");
    return {{"id", delayed ? "delayed" : "normal"}, {"cycles", cycles}, {"keys", keys},
        {"warmup_cycles", profile.warmup}, {"host", "synthetic STA UILess; deferred delivery without sleeps"},
        {"key", key_samples.Report(recording)}, {"edit", edit_samples.Report(recording)},
        {"queue_delay_ns", bench::Distribution(queue_delay)}, {"pending_sessions_peak", pending_peak},
        {"pending_after_drain", 0}, {"requeues", requeues},
        {"tracked_live_bytes_peak_above_start", recording ? Json(retained_peak) : Json(nullptr)},
        {"tracked_live_bytes_after_enqueue", recording ? Json(live_after_enqueue) : Json(nullptr)},
        {"tracked_live_bytes_after_drain", recording ? Json(live_after_drain) : Json(nullptr)},
        {"tracked_live_bytes_after_teardown", recording ? Json(final_live) : Json(nullptr)},
        {"heap_before", MemoryJson(before_memory)}, {"heap_after_enqueue", MemoryJson(queued_memory)},
        {"heap_after_drain", MemoryJson(drained_memory)}, {"heap_after_teardown", MemoryJson(final_memory)},
        {"failures", 0}};
}

KeyProcessResult SyntheticSnapshot() {
    KeyProcessResult snapshot;
    snapshot.composition_text = L"a";
    for (size_t index = 0; index < 50; ++index) {
        std::wstring word = std::format(L"sample-{:06}", index);
        word.resize(64, L'x');
        snapshot.all_candidates.push_back(word);
        snapshot.all_display_candidates.push_back(word);
        if (index < 5) snapshot.page_candidates.push_back(word);
    }
    return snapshot;
}

Json RunSnapshotCopies(const bench::Profile& profile, bool recording) {
    const auto context = MakeComObject<MockTfContext>();
    const auto snapshot = SyntheticSnapshot();
    const EditSessionTicket ticket{{1, 1}, context.Get()};
    Samples samples(profile.samples * profile.rounds);
    const uint64_t live_before = allocation::Read().live_bytes;
    for (size_t round = 0; round < profile.rounds; ++round) {
        for (size_t sample = 0; sample < profile.samples + profile.warmup; ++sample) {
            const auto before = allocation::Read();
            const bool previous = allocation::SetRecording(recording && sample >= profile.warmup);
            const auto start = bench::Clock::now();
            {
                const CompositionEditTask task(context, snapshot, ticket, GUID_NULL);
                const auto callback = MakeComObject<LambdaEditSession>([task](TfEditCookie) -> HRESULT {
                    return task.Snapshot().all_candidates.size() == 50 &&
                        task.Snapshot().all_display_candidates.size() == 50 &&
                        task.Snapshot().page_candidates.size() == 5 ? S_OK : E_UNEXPECTED;
                });
                CheckResult(callback->DoEditSession(1), "Captured snapshot callback");
            }
            const auto end = bench::Clock::now();
            const auto after = allocation::Read();
            allocation::SetRecording(previous);
            if (sample >= profile.warmup) samples.Add(start, end, before, after);
        }
    }
    Require(allocation::Read().live_bytes == live_before, "Snapshot capture retained allocations");
    if (recording) {
        Require(std::ranges::all_of(samples.allocations, [](uint64_t count) noexcept { return count > 0; }),
            "Snapshot copy allocation samples were empty");
    }
    Json result = samples.Report(recording);
    result["id"] = "snapshot_callback_copy";
    result["candidates"] = 50;
    result["display_candidates"] = 50;
    result["page_candidates"] = 5;
    result["word_payload_chars"] = 64;
    result["snapshot_object_bytes"] = sizeof(KeyProcessResult);
    result["snapshot_text_code_units"] = 1 + (50 + 50 + 5) * 64;
    result["tracked_live_bytes_after_release"] = recording ? Json(live_before) : Json(nullptr);
    return result;
}

Json RunSuite(const bench::Profile& profile, const std::filesystem::path& dictionary) {
    Json result = Json::object();
    for (const bool recording : {false, true}) {
        if (recording && !allocation::Instrumented()) continue;
        const auto label = recording ? "counter_enabled" : "counter_disabled";
        result[label] = Json::array({
            RunInput(profile, dictionary, false, recording),
            RunInput(profile, dictionary, true, recording),
            RunSnapshotCopies(profile, recording)});
    }
    return result;
}

struct MetricsRun {
    bench::Profile profile;
    std::filesystem::path dictionary;
    Json samples;
    uint64_t records = 0;
    uint64_t keys = 0;
    uint64_t candidate_limit = 0;
    uint64_t unexpected = 0;
};
thread_local MetricsRun* current_metrics = nullptr;

void MeasureWithMetrics() {
    Require(current_metrics != nullptr && metrics::ReadCaptureState().enabled, "Private metrics were not enabled");
    current_metrics->samples = RunSuite(current_metrics->profile, current_metrics->dictionary);
}

ULONG ObserveMetrics(EVENT_RECORD& record) {
    monitor::MetricRecord decoded;
    const ULONG error = monitor::DecodeMetricEvent(record, 1, decoded);
    if (error != ERROR_SUCCESS) return error;
    if (const auto* event = std::get_if<metrics::Event>(&decoded.payload)) {
        Require(current_metrics != nullptr, "Missing input metric observer");
        ++current_metrics->records;
        if (event->metric == metrics::Metric::KeyCallback) ++current_metrics->keys;
        if (event->work.truncation == metrics::TruncationReason::CandidateLimit) ++current_metrics->candidate_limit;
        if (event->outcome == metrics::Outcome::Failure || event->outcome == metrics::Outcome::Exception ||
            event->outcome == metrics::Outcome::Rejected || event->outcome == metrics::Outcome::Stale ||
            (event->outcome == metrics::Outcome::Incomplete &&
             event->work.truncation != metrics::TruncationReason::CandidateLimit)) ++current_metrics->unexpected;
    }
    return ERROR_SUCCESS;
}
} // namespace

int wmain(int argc, wchar_t* argv[]) {
    try {
        const auto options = bench::ParseOptions(std::span(argv, gsl::narrow_cast<size_t>(argc)));
        bench::CheckStatistics();
        CheckAllocationCounter();
        const qiqi::test::ConfigTestEnvironment environment;
        const auto previous_notification =
            SetStandaloneCompartmentIncrementOverrideForTest(&IgnoreStandaloneNotification);
        const auto restore_notification = gsl::finally([previous_notification]() noexcept {
            SetStandaloneCompartmentIncrementOverrideForTest(previous_notification);
        });
        Require(::ImmDisableIME(gsl::narrow_cast<DWORD>(-1)) != FALSE, "Disable input benchmark IME activation");
        CheckResult(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "Initialize input benchmark COM");
        const auto uninitialize = gsl::finally([]() noexcept { ::CoUninitialize(); });
        g_dll_instance = ::GetModuleHandleW(nullptr);
        const auto dictionary = environment.AppDataDirectory() / L"primary.txt";
        const std::string source = bench::SyntheticDictionary(1000, 64);
        CheckResult(WriteFileAtomicallyResult(dictionary,
            {reinterpret_cast<const uint8_t*>(source.data()), source.size()}), "Write synthetic primary dictionary");
        std::string fingerprint;
        CheckResult(dict_import::Fingerprint(source, fingerprint), "Hash synthetic primary dictionary");
        MetricsRun metrics_run{options.profile, dictionary};
        current_metrics = &metrics_run;
        const auto clear_metrics = gsl::finally([]() noexcept { current_metrics = nullptr; });
        const int captured = qiqi::test::RunMetricsEtwTest(&ObserveMetrics, &MeasureWithMetrics);
        if (captured != 0) return captured;
        const size_t modes = allocation::Instrumented() ? 2 : 1;
        const size_t cycles = options.profile.check ? 64 : 512;
        const size_t expected_keys = modes * 2 * 2 * (cycles + options.profile.warmup);
        Require(metrics_run.keys == expected_keys && metrics_run.records > metrics_run.keys &&
            metrics_run.candidate_limit > 0 && metrics_run.unexpected == 0,
            "Private metrics count/outcome mismatch");
        Require(!metrics::ReadCaptureState().enabled, "Metrics-off phase is not disabled");
        const auto without_metrics = RunSuite(options.profile, dictionary);
        Require(!metrics::ReadCaptureState().enabled, "Metrics-off phase changed capture state");
        const auto diagnostics = metrics::Diagnostics();
        Require(diagnostics.clock == 0 && diagnostics.identity == 0 &&
            diagnostics.protocol == 0 && diagnostics.write == 0, "Metric diagnostics reported failures");
        Json report{{"schema", 1}, {"kind", "input_memory"},
            {"profile", options.profile.check ? "check" : "benchmark"}, {"environment", bench::Environment()},
            {"allocation_instrumented", allocation::Instrumented()},
            {"allocation_counter_self_test", allocation::Instrumented() ? "passed" : "not_instrumented"},
            {"allocation_scope", "C++ new/new[] on the benchmark thread; frees tracked on any thread; excludes native/COM/CRT malloc"},
            {"configuration_route", "private registry override; absolute timings include fixture configuration reads"},
            {"synthetic_sequence", "alternating query/cancel"},
            {"allocator_header_in_requested_bytes", false},
            {"snapshot_scope", "actual CompositionEditTask and LambdaEditSession capture/copy/destruction"},
            {"heap_interpretation", "Process private/working-set observations, not proof of leaks, fragmentation or cache ownership."},
            {"percentile_method", "nearest-rank over actual per-key/per-edit samples"},
            {"measurement_order", "metrics enabled then disabled; counter disabled then enabled"},
            {"fixture", {{"dictionary_records", 1000}, {"word_chars", 64}, {"dictionary_sha256", fingerprint}}},
            {"metrics_on", metrics_run.samples}, {"metrics_off", without_metrics},
            {"private_metric_records", metrics_run.records}, {"key_callback_metric_records", metrics_run.keys},
            {"candidate_limit_events", metrics_run.candidate_limit}, {"unexpected_metric_outcomes", metrics_run.unexpected}};
        Require(::GetModuleHandleW(L"qiqiime.dll") == nullptr, "Installed IME leaked into input benchmark");
        bench::WriteReport(options.report, report);
        std::cout << "[BENCH] " << report.dump() << '\n';
        log::Shutdown();
        return 0;
    } catch (const std::exception& error) {
        allocation::SetRecording(false);
        std::fprintf(stderr, "[FAIL] Input allocation benchmark: %s\n", error.what());
        return 1;
    }
}
