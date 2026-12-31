// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/log/logger.h"
#include "common/log/etwreg.h"
#include "common/log/etwwrite.h"
#include "common/log/metric.h"
#include "common/support/RAII.h"
#include "common/version.h"

#include <windows.h>
#include <evntrace.h>

namespace {
ULONG WINAPI QiQiWriteEtwEvent(
    REGHANDLE provider, PCEVENT_DESCRIPTOR descriptor, LPCGUID activity, LPCGUID related,
    ULONG count, PEVENT_DATA_DESCRIPTOR data) noexcept {
    const ULONG error = qiqi::log::detail::WriteEtwEvent(
        provider, descriptor, activity, related, count, data, ::EventWriteTransfer, ::OutputDebugStringA);
    if (error != ERROR_SUCCESS && descriptor &&
        (descriptor->Keyword & std::to_underlying(qiqi::log::Keyword::Metrics)) != 0) {
        qiqi::metrics::RecordFailure(qiqi::metrics::FailureKind::Write, HRESULT_FROM_WIN32(error));
    }
    return error;
}
} // namespace

// The SDK hook observes actual write errors without recursively writing another ETW event.
#define TLG_EVENT_WRITE_TRANSFER QiQiWriteEtwEvent
#include <TraceLoggingProvider.h>
#include <winmeta.h>
#include <gsl/gsl>

#include <atomic>
#include <array>
#include <cstdio>
#include <cwchar>

#pragma warning(push)
#pragma warning(disable : 26447 26477 26812)
#ifdef QIQI_COMMON_TEST_LOGGER
TRACELOGGING_DEFINE_PROVIDER(
    g_qiqi_etw_provider,
    "QiQiIME.CommonTest.TraceLogging",
    (0xb09049b2, 0xd3d6, 0x404b, 0x90, 0x4d, 0xc5, 0xe2, 0x20, 0x31, 0x13, 0x92));
#elif defined(QIQI_WUBI_ANNOTATOR_LOGGER)
TRACELOGGING_DEFINE_PROVIDER(
    g_qiqi_etw_provider,
    "QiQiIME.WubiAnnotator.TraceLogging",
    (0xea046d79, 0x3e67, 0x4be5, 0x83, 0x00, 0x6b, 0x09, 0x93, 0x0e, 0x7f, 0x06));
#else
// Works inside UWP/AppContainer/Low-Integrity sandboxes without filesystem permissions, with low idle overhead.
TRACELOGGING_DEFINE_PROVIDER(
    g_qiqi_etw_provider,
    "QiQiIME.TraceLogging",
    (0x8e7b9d31, 0x5a42, 0x4c81, 0x9f, 0x11, 0x20, 0x26, 0x10, 0x29, 0x00, 0x99));
#endif
#pragma warning(pop)

namespace qiqi::log {

namespace {

#ifndef QIQI_WUBI_ANNOTATOR_LOGGER
std::atomic<uint64_t> g_metrics_generation{0};
std::atomic<bool> g_metric_metadata_pending{false};
#endif
std::atomic<ExternalLogWriter>
    g_external_log_writer{nullptr};
ULONG RegisterProvider() noexcept;
void UnregisterProvider() noexcept;
constinit detail::EtwRegistration g_provider_registration{RegisterProvider, UnregisterProvider};

#pragma warning(push)
#pragma warning(disable : 26447 26477 26812)
#ifndef QIQI_WUBI_ANNOTATOR_LOGGER
void EmitMetricMetadata() noexcept {
    const auto identity = metrics::ModuleInstance();
    if (FAILED(identity.error)) {
        metrics::RecordFailure(metrics::FailureKind::Identity, identity.error);
        return;
    }
    const auto counts = metrics::Diagnostics();
    TraceLoggingWrite(g_qiqi_etw_provider, "QiQiMetricInstance",
        TraceLoggingLevel(WINEVENT_LEVEL_LOG_ALWAYS),
        TraceLoggingKeyword(std::to_underlying(Keyword::Metrics)),
        TraceLoggingUInt16(metrics::kSchemaVersion, "schema_version"),
        TraceLoggingGuid(identity.id, "instance_id"),
        TraceLoggingString(version::kFullVersion.data(), "build_version"),
        TraceLoggingString(version::kArch.data(), "architecture"),
        TraceLoggingUInt64(g_metrics_generation.load(), "capture_generation"),
        TraceLoggingUInt64(counts.protocol, "protocol_errors"),
        TraceLoggingUInt64(counts.clock, "clock_errors"),
        TraceLoggingUInt64(counts.identity, "identity_errors"),
        TraceLoggingUInt64(counts.write, "write_errors"),
        TraceLoggingUInt64(counts.interrupted, "interrupted_samples"));
}

void FlushMetricMetadata() noexcept {
    if (g_provider_registration.IsRegistered() && g_metric_metadata_pending.exchange(false) &&
        ::TraceLoggingProviderEnabled(g_qiqi_etw_provider, 0, std::to_underlying(Keyword::Metrics))) {
        EmitMetricMetadata();
    }
}

void NTAPI OnProviderEnabled(LPCGUID, ULONG control, UCHAR, ULONGLONG, ULONGLONG,
    PEVENT_FILTER_DESCRIPTOR, PVOID) noexcept {
    const ScopedLastErrorRestore preserve_error;
    if (control == EVENT_CONTROL_CODE_ENABLE_PROVIDER || control == EVENT_CONTROL_CODE_DISABLE_PROVIDER) {
        ++g_metrics_generation;
    }
    if (control != EVENT_CONTROL_CODE_DISABLE_PROVIDER &&
        ::TraceLoggingProviderEnabled(g_qiqi_etw_provider, 0, std::to_underlying(Keyword::Metrics))) {
        // Registration callbacks can precede publication of the SDK registration handle.
        g_metric_metadata_pending = true;
        FlushMetricMetadata();
    }
}
#endif
#pragma warning(pop)

ULONG RegisterProvider() noexcept {
#ifdef QIQI_WUBI_ANNOTATOR_LOGGER
    const HRESULT error = ::TraceLoggingRegister(g_qiqi_etw_provider);
#else
    const HRESULT error = ::TraceLoggingRegisterEx(g_qiqi_etw_provider, OnProviderEnabled, nullptr);
#endif
    if (FAILED(error)) {
        std::array<char, 128> message{};
        std::snprintf(message.data(), message.size(),
#ifdef QIQI_WUBI_ANNOTATOR_LOGGER
                      "QiQiIME.WubiAnnotator: TraceLoggingRegister failed (hr=0x%08lX)\n",
#else
                      "QiQiIME: TraceLoggingRegisterEx failed (hr=0x%08lX)\n",
#endif
                      gsl::narrow_cast<unsigned long>(error));
        ::OutputDebugStringA(message.data());
    }
    return gsl::narrow_cast<ULONG>(error);
}

void UnregisterProvider() noexcept { ::TraceLoggingUnregister(g_qiqi_etw_provider); }

std::string_view GetProcessName() noexcept {
    static const std::string kProcName = []() noexcept -> std::string {
        try {
            std::array<wchar_t, MAX_PATH> path{};
            const DWORD length = ::GetModuleFileNameW(nullptr, path.data(), gsl::narrow_cast<DWORD>(path.size()));
            if (length > 0 && length < path.size()) {
                const std::wstring_view full_path(path.data(), length);
                const size_t sep = full_path.find_last_of(L'\\');
                const std::wstring_view file_view =
                    (sep == std::wstring_view::npos) ? full_path : full_path.substr(sep + 1);
                const int bytes = ::WideCharToMultiByte(
                    CP_UTF8, 0, file_view.data(), gsl::narrow_cast<int>(file_view.size()), nullptr, 0, nullptr, nullptr);
                if (bytes > 0) {
                    std::string result(gsl::narrow_cast<size_t>(bytes), '\0');
                    if (::WideCharToMultiByte(
                            CP_UTF8, 0, file_view.data(), gsl::narrow_cast<int>(file_view.size()),
                            result.data(), bytes, nullptr, nullptr) > 0) {
                        return result;
                    }
                }
            }
        } catch (...) {
            ReportLoggingFailure();
        }
        return "qiqiime";
    }();
    return kProcName;
}

constexpr UCHAR ToEtwLevel(Level level) noexcept {
    switch (level) {
        case Level::trace:
        case Level::debug:    return WINEVENT_LEVEL_VERBOSE;
        case Level::info:     return WINEVENT_LEVEL_INFO;
        case Level::warn:     return WINEVENT_LEVEL_WARNING;
        case Level::err:
        case Level::critical: return WINEVENT_LEVEL_ERROR;
        case Level::off:
        default:              return 0;
    }
}

#pragma warning(push)
#pragma warning(disable : 26447 26477 26812)
bool IsEtwEnabledForLevel(Level level, Keyword keyword) noexcept {
    const UCHAR etw_level = ToEtwLevel(level);
    const Keyword norm_kw = NormalizeKeyword(keyword);
    return etw_level != 0 &&
           g_provider_registration.IsRegistered() &&
           (::TraceLoggingProviderEnabled(
                g_qiqi_etw_provider, etw_level, std::to_underlying(norm_kw)) != FALSE);
}

template <Keyword Kw, Opcode Op>
void EmitEtwWithMetadata(
    Level level,
    std::string_view proc_name,
    std::string_view message,
    const GUID* activity_id,
    const GUID* related_activity_id,
    const GUID* trace_id) noexcept {
    constexpr ULONGLONG kKeywordMask = std::to_underlying(Kw);
    constexpr UCHAR kOpcodeVal = std::to_underlying(Op);
    const int msg_len = gsl::narrow_cast<int>(message.size());
    const int proc_len = gsl::narrow_cast<int>(proc_name.size());
    const GUID* const effective_activity = (activity_id != nullptr) ? activity_id : &GUID_NULL;
    const GUID* const effective_related =
        (related_activity_id != nullptr && *related_activity_id != GUID_NULL) ? related_activity_id : nullptr;
    const GUID effective_trace =
        trace_id ? *trace_id : GUID_NULL;

    switch (level) {
        case Level::trace:
        case Level::debug:
            TraceLoggingWriteActivity(
                g_qiqi_etw_provider,
                "QiQiLogVerbose",
                effective_activity,
                effective_related,
                TraceLoggingLevel(WINEVENT_LEVEL_VERBOSE),
                TraceLoggingKeyword(kKeywordMask),
                TraceLoggingOpcode(kOpcodeVal),
                TraceLoggingCountedString(proc_name.data(), proc_len, "process"),
                TraceLoggingCountedString(message.data(), msg_len, "message"),
                TraceLoggingGuid(effective_trace, "trace_id"));
            break;
        case Level::info:
            TraceLoggingWriteActivity(
                g_qiqi_etw_provider,
                "QiQiLogInfo",
                effective_activity,
                effective_related,
                TraceLoggingLevel(WINEVENT_LEVEL_INFO),
                TraceLoggingKeyword(kKeywordMask),
                TraceLoggingOpcode(kOpcodeVal),
                TraceLoggingCountedString(proc_name.data(), proc_len, "process"),
                TraceLoggingCountedString(message.data(), msg_len, "message"),
                TraceLoggingGuid(effective_trace, "trace_id"));
            break;
        case Level::warn:
            TraceLoggingWriteActivity(
                g_qiqi_etw_provider,
                "QiQiLogWarning",
                effective_activity,
                effective_related,
                TraceLoggingLevel(WINEVENT_LEVEL_WARNING),
                TraceLoggingKeyword(kKeywordMask),
                TraceLoggingOpcode(kOpcodeVal),
                TraceLoggingCountedString(proc_name.data(), proc_len, "process"),
                TraceLoggingCountedString(message.data(), msg_len, "message"),
                TraceLoggingGuid(effective_trace, "trace_id"));
            break;
        case Level::err:
        case Level::critical:
            TraceLoggingWriteActivity(
                g_qiqi_etw_provider,
                "QiQiLogError",
                effective_activity,
                effective_related,
                TraceLoggingLevel(WINEVENT_LEVEL_ERROR),
                TraceLoggingKeyword(kKeywordMask),
                TraceLoggingOpcode(kOpcodeVal),
                TraceLoggingCountedString(proc_name.data(), proc_len, "process"),
                TraceLoggingCountedString(message.data(), msg_len, "message"),
                TraceLoggingGuid(effective_trace, "trace_id"));
            break;
        case Level::off:
        default:
            break;
    }
}

template <Keyword Kw>
void EmitEtwForKeyword(
    Level level,
    Opcode opcode,
    std::string_view proc_name,
    std::string_view message,
    const GUID* activity_id,
    const GUID* related_activity_id,
    const GUID* trace_id) noexcept {
    switch (NormalizeOpcode(opcode)) {
        case Opcode::Start:
            EmitEtwWithMetadata<Kw, Opcode::Start>(
                level, proc_name, message, activity_id, related_activity_id, trace_id);
            break;
        case Opcode::Stop:
            EmitEtwWithMetadata<Kw, Opcode::Stop>(
                level, proc_name, message, activity_id, related_activity_id, trace_id);
            break;
        case Opcode::Info:
        default:
            EmitEtwWithMetadata<Kw, Opcode::Info>(
                level, proc_name, message, activity_id, related_activity_id, trace_id);
            break;
    }
}

void EmitEtwTraceEvent(
    Level level,
    std::string_view proc_name,
    std::string_view message,
    const LogContext& context) noexcept {
    switch (NormalizeKeyword(context.keyword)) {
        case Keyword::Lifecycle:
            EmitEtwForKeyword<Keyword::Lifecycle>(
                level, context.opcode, proc_name, message, context.activity_id,
                context.related_activity_id, context.trace_id);
            break;
        case Keyword::Input:
            EmitEtwForKeyword<Keyword::Input>(
                level, context.opcode, proc_name, message, context.activity_id,
                context.related_activity_id, context.trace_id);
            break;
        case Keyword::Composition:
            EmitEtwForKeyword<Keyword::Composition>(
                level, context.opcode, proc_name, message, context.activity_id,
                context.related_activity_id, context.trace_id);
            break;
        case Keyword::Dictionary:
            EmitEtwForKeyword<Keyword::Dictionary>(
                level, context.opcode, proc_name, message, context.activity_id,
                context.related_activity_id, context.trace_id);
            break;
        case Keyword::Sync:
            EmitEtwForKeyword<Keyword::Sync>(
                level, context.opcode, proc_name, message, context.activity_id,
                context.related_activity_id, context.trace_id);
            break;
        case Keyword::UI:
            EmitEtwForKeyword<Keyword::UI>(
                level, context.opcode, proc_name, message, context.activity_id,
                context.related_activity_id, context.trace_id);
            break;
        case Keyword::Config:
            EmitEtwForKeyword<Keyword::Config>(
                level, context.opcode, proc_name, message, context.activity_id,
                context.related_activity_id, context.trace_id);
            break;
        case Keyword::Metrics:
            return;
        case Keyword::General:
        default:
            EmitEtwForKeyword<Keyword::General>(
                level, context.opcode, proc_name, message, context.activity_id,
                context.related_activity_id, context.trace_id);
            break;
    }
}
#pragma warning(pop)

} // namespace

GUID CreateActivityId() noexcept {
    GUID id{};
    return CreateActivityIdResult(id) == ERROR_SUCCESS ? id : GUID_NULL;
}

ULONG CreateActivityIdResult(GUID& id) noexcept {
    return detail::CreateEtwActivityId(id, ::EventActivityIdControl, ::OutputDebugStringA);
}

bool MetricsEnabled() noexcept {
#ifdef QIQI_WUBI_ANNOTATOR_LOGGER
    return false;
#else
    return g_provider_registration.IsRegistered() &&
        (::TraceLoggingProviderEnabled(g_qiqi_etw_provider, 0, std::to_underlying(Keyword::Metrics)) != FALSE);
#endif
}

uint64_t MetricsCaptureGeneration() noexcept {
#ifdef QIQI_WUBI_ANNOTATOR_LOGGER
    return 0;
#else
    return g_metrics_generation.load();
#endif
}

#pragma warning(push)
#pragma warning(disable : 26447 26477 26812)
void WriteMetric(const metrics::Event& event) noexcept {
    if (!MetricsEnabled()) {
        if (event.capture_generation != 0) metrics::RecordInterrupted();
        return;
    }
#ifndef QIQI_WUBI_ANNOTATOR_LOGGER
    const ScopedLastErrorRestore preserve_error;
    if (metrics::Validate(event) != metrics::ValidationError::None ||
        event.instance_id != metrics::ModuleInstance().id) {
        metrics::RecordFailure(metrics::FailureKind::Protocol, E_INVALIDARG);
        return;
    }
    if (event.capture_generation != g_metrics_generation.load()) {
        metrics::RecordInterrupted();
        return;
    }
#define QIQI_METRIC_FIELDS \
    TraceLoggingLevel(WINEVENT_LEVEL_LOG_ALWAYS), \
    TraceLoggingKeyword(std::to_underlying(Keyword::Metrics)), \
    TraceLoggingUInt16(event.schema_version, "schema_version"), \
    TraceLoggingGuid(event.instance_id, "instance_id"), \
    TraceLoggingUInt64(event.capture_generation, "capture_generation"), \
    TraceLoggingUInt64(event.service_id, "service_id"), \
    TraceLoggingUInt64(event.operation_id, "operation_id"), \
    TraceLoggingUInt64(event.parent_operation_id, "parent_operation_id"), \
    TraceLoggingUInt8(std::to_underlying(event.metric), "metric"), \
    TraceLoggingUInt8(std::to_underlying(event.phase), "phase"), \
    TraceLoggingUInt8(std::to_underlying(event.outcome), "outcome"), \
    TraceLoggingUInt8(std::to_underlying(event.error_domain), "error_domain"), \
    TraceLoggingUInt32(event.error_code, "error_code"), \
    TraceLoggingUInt8(std::to_underlying(event.mode), "mode"), \
    TraceLoggingUInt8(std::to_underlying(event.source), "source"), \
    TraceLoggingUInt64(event.work.work_items, "work_items"), \
    TraceLoggingUInt64(event.work.candidate_count, "candidate_count"), \
    TraceLoggingUInt64(event.work.cache_hits, "cache_hits"), \
    TraceLoggingUInt64(event.work.cache_misses, "cache_misses"), \
    TraceLoggingUInt8(std::to_underlying(event.work.truncation), "truncation")
    const GUID* const related = event.related_activity_id != GUID_NULL ? &event.related_activity_id : nullptr;
    if (event.phase == metrics::Phase::Begin) {
        TraceLoggingWriteActivity(g_qiqi_etw_provider, "QiQiMetric", &event.activity_id, related, QIQI_METRIC_FIELDS);
    } else {
        TraceLoggingWriteActivity(g_qiqi_etw_provider, "QiQiMetric", &event.activity_id, related, QIQI_METRIC_FIELDS,
            TraceLoggingUInt64(*event.duration_ns, "duration_ns"));
    }
#undef QIQI_METRIC_FIELDS
#endif
}
#pragma warning(pop)

void InitLogger() noexcept {
    std::ignore = EnsureInitialized();
}

bool EnsureInitialized() noexcept {
    if (g_external_log_writer.load(
            std::memory_order_acquire)) {
        return true;
    }
    const ULONG error = g_provider_registration.EnsureRegistered();
#ifndef QIQI_WUBI_ANNOTATOR_LOGGER
    if (error == ERROR_SUCCESS) FlushMetricMetadata();
#endif
    return error == ERROR_SUCCESS;
}

bool CheckHResult(int32_t hr, std::string_view operation, Level level, const LogContext& context) noexcept {
    if (hr >= 0) {
        return true;
    }

    const ScopedLastErrorRestore preserve_error;
    LogWithContext(level, context, "{} failed (hr=0x{:08x})", operation, gsl::narrow_cast<unsigned int>(hr));
    return false;
}

void ReportLoggingFailure() noexcept {
    ::OutputDebugStringA("QiQiIME: logging failed with a formatting, allocation or encoding error\n");
}

GUID ProviderId() noexcept {
    return ::TraceLoggingProviderId(g_qiqi_etw_provider);
}

bool IsEtwProviderRegistered() noexcept {
    if (g_external_log_writer.load(
            std::memory_order_acquire)) {
        return true;
    }
    return g_provider_registration.IsRegistered();
}

bool IsLogSinkActive() noexcept {
    if (g_external_log_writer.load(
            std::memory_order_acquire)) {
        return true;
    }
    return g_provider_registration.IsRegistered() &&
           (::TraceLoggingProviderEnabled(g_qiqi_etw_provider, 0, 0) != FALSE);
}

bool ShouldLog(Level level, Keyword keyword) noexcept {
    if (keyword == Keyword::Metrics) return false;
    if (g_external_log_writer.load(
            std::memory_order_acquire)) {
        return level != Level::off;
    }
    return IsEtwEnabledForLevel(level, keyword);
}

void WriteLogMessage(Level level, std::string_view message, const LogContext& context) noexcept {
    if (context.keyword == Keyword::Metrics) {
        metrics::RecordFailure(metrics::FailureKind::Protocol, E_INVALIDARG);
        return;
    }
    if (const auto writer =
            g_external_log_writer.load(
                std::memory_order_acquire)) {
        writer(level, message, context);
        return;
    }
    if (!IsEtwEnabledForLevel(level, context.keyword)) {
        return;
    }
    const std::string_view proc_name = GetProcessName();

    EmitEtwTraceEvent(level, proc_name, message, context);
}

void Shutdown() noexcept {
    g_provider_registration.Shutdown();
}

void SetExternalLogWriter(
    ExternalLogWriter writer) noexcept {
    g_external_log_writer.store(
        writer,
        std::memory_order_release);
}

} // namespace qiqi::log
