# Local Performance Metrics

## Current implementation

Metrics are local, explicitly enabled, and consumed by `QiQiIMELogMonitor.exe`.
The implementation includes typed ETW events, gated RAII timing, strict decoding,
an independent bounded queue, aggregation, a Metrics view, and JSON export.

Production instrumentation covers focus total/reload/position, handled key
callbacks, candidate queries and presentation, actual host edit sessions, text
commit, and composition cleanup. An accepted edit-session request is not recorded
as a completed host operation; synchronous terminal events come from the actual
callback, and stale/requeued or rejected work has an explicit outcome.
There is no host-resource polling service or long-term trend collector.
Full instrumentation-overhead and cross-process acceptance remain incomplete.

To collect, stop capture, select **Metrics view**, and start **Logs + Metrics**.
Switching views while running does not change the subscription.
See the [logging guide](log.md#metrics-capture) for operating details.

## Protocol and instrumentation

The [shared protocol](../src/common/log/metric.h) uses schema version 3 and the existing
`QiQiIME.TraceLogging` provider:

| Event or keyword | Purpose |
| --- | --- |
| `QiQiMetric` | Typed measurement, not parsed diagnostic message text |
| `QiQiMetricInstance` | Module identity, build/architecture, provider generation, diagnostic snapshot |
| `Metrics = 0x0100` | Explicit metrics subscription |
| `Logs = 0x00FF` | Ordinary diagnostics only |

Metrics require a separate subscription from ordinary logs. Without a metrics
subscription, synchronous scopes do not read the timing clock or allocate an
operation ID/instance GUID; a zero service ID is also explicitly inactive for
non-service engine/tool callers. Candidate scan counters are populated only by
an active metrics scope. The enable-state check and nullable-statistics branch
still have a cost.

Each measurement carries:

- `schema_version`, module `instance_id`, and provider `capture_generation`;
- numeric `service_id`, `operation_id`, and `parent_operation_id`;
- finite `metric`, `phase`, `outcome`, `mode`, and `source` enums;
- integer `duration_ns` when applicable;
- work counters: scanned/indexed work items, submitted candidate count, attached
  dictionary-view cache hits/misses, and a finite truncation reason
  (`none`, candidate limit, scan budget, or time budget);
- explicit `error_domain` and actual `error_code`;
- PID/TID, event time, and explicit activity/related activity from ETW metadata.

The monitor's capture generation is separate from the provider's generation.
Module metadata is requested when capture starts; missing, mismatched, or stale
metadata must not be replaced with guessed architecture or version information.
Unknown versions, malformed types, invalid enums, and missing fields are rejected
from statistics with separate diagnostics.

### Timing and outcomes

[Scope](../src/common/log/metric.h) uses a monotonic clock and checked integer
nanosecond conversion. Callers explicitly set outcomes: destruction is not
implicit success. Unset results become `Incomplete`; exceptional exits become
`Exception`. Timing failure excludes the sample rather than fabricating zero.

Synchronous work uses `Complete`; asynchronous protocols use `Begin` and one
`End` with a stable operation ID. Distinguish success, failure, cancellation,
staleness, rejection, unhandled work, and incomplete observation.
Changing subscription mid-operation invalidates the sampled generation.

Do not change TSF threading, request order, lifetime, or input behavior to collect
metrics. Actual host writes, attribute clearing, and composition termination need
their own results; outer callback success or queue acceptance is insufficient.

## Aggregation semantics

[Aggregation](../src/tools/logmonitor/aggregate.h) is independent of the displayed
log buffer. Clearing/filtering logs or pausing auto-scroll does not alter samples.
The ETW callback validates and queues; the monitor consumes batches separately.

- Durations use 512 histogram buckets: a zero bucket, geometric finite bounds
  through 60 seconds, and an overflow bucket. Maximum duration remains exact.
- Percentiles use nearest-rank bucket upper bounds, not exact durations. P50 needs
  one sample, P95 needs 100, and P99 needs 1,000. Missing/insufficient samples and
  overflow have explicit states, not fabricated zero values.
- Success and failure timing distributions are separate. Merge counts and
  histograms before computing percentiles; do not average percentiles or rates.
- Failure rate is `failure / (success + failure)`. No denominator is not `0%`.
- Cumulative coverage is observed terminal events divided by observed intents.
  Stop-inferred incomplete operations are not observed terminal events.
- Recent statistics use the monitor's receive clock: the current second and
  previous 59 seconds. This is not an exact ETW event-time window. Recent coverage
  is not applicable; pending operations always show the current count.
- Stopping drains the queue, freezes windows, and marks pending work incomplete.
  Clearing metrics starts a new statistics interval without resetting capture
  loss counters or allowing late old terminals to count again.

Operation keys include capture generation, PID, module instance, service, and
operation ID. Duplicate events do not count twice. Remembered keys remain for
the capture so eviction cannot silently admit late duplicates.

### Storage limits and integrity

| Resource | Current limit |
| --- | --- |
| Metrics queue | 2,000 records / 4 MiB |
| Module instances | 32 |
| Services per instance | 16 |
| Dimensions per service | 32 |
| Pending asynchronous operations | 4,096 |
| Error codes per dimension | 32, then an "other errors" count |
| Aggregator allocation budget | 64 MiB |

Limits apply independently; the 64 MiB budget does not allow every dimension to
be fully populated at once. Histograms/window buckets are allocated lazily.
GUI rows, export snapshots, and serialized output are outside this aggregation
budget; it is not a process working-set limit.

Show ETW event/buffer loss, queue rejection, decode/protocol errors, allocation
failure, aggregation rejection, and provider diagnostic deltas separately.
Unattributed loss conservatively marks the capture incomplete. Clearing the
display does not make it complete; no detected loss is not proof of completeness.

Current threshold presets are 5 ms for key callback and candidate update, 2 ms
for candidate query, and 20 ms for host commit and edit session. Generic focus
samples have no threshold because they do not distinguish hot checks from actual
reloads.
These are engineering attention lines, not performance guarantees.

## JSON export

From Metrics view, export a versioned UTF-8 snapshot. The
[exporter](../src/tools/logmonitor/export.cpp) owns the snapshot before showing
the save dialog, so ongoing capture/clear operations cannot rewrite it.
Empty captures and filters with no matches still produce valid empty snapshots.

| Root field | Meaning |
| --- | --- |
| `format`, `format_version` | `"qiqiime.metrics"`, format version 1 |
| `tool`, `protocol_version` | Exporting tool and event schema versions |
| `capture` | Capture generation/state and observed receive-clock boundaries |
| `window` | Cumulative/recent selection, receive-clock rules, frozen state |
| `filters` | Instance, metric, outcome, and mode selection |
| `histogram_definition` | Nanosecond units, bucket bounds, overflow and percentile rules |
| `thresholds_ns` | Configured attention thresholds; unconfigured values are `null` |
| `instances` | Capture-local aliases, build/architecture, protocol and diagnostics |
| `dimensions` | Per-dimension counts, coverage, errors, and timing distributions |
| `dimensions[].counts.work` | Sums of work items, candidate counts, cache hits/misses and candidate-limit, scan-budget, and time-budget truncations |
| `integrity` | Loss, rejection, generation, and source diagnostic information |

Receive ticks are not UTC or exact ETW API start/stop times. The statistics start
after a clear is separate from capture start. Outcome filtering selects timing
distributions without rewriting a dimension's complete count denominators.

No sample, insufficient sample, overflow, unconfigured threshold, and missing
denominator use explicit states and `null`, not invented values. Successful and
failed histograms plus the selected timing distribution are exported separately.

Counts, service IDs, error codes, and nanoseconds are exact JSON integers,
including `uint64_t`. Readers must preserve them; JavaScript `Number` cannot
exactly represent integers above `2^53-1`.

Instances use aliases such as `instance-1`. Export does not include raw logs,
PID, module/activity GUIDs, process names, input text, or private paths.
This does not sanitize an ordinary diagnostic export made separately.

Serialized output has its own 64 MiB limit. Cancellation, serialization, or write
failure preserves the in-memory snapshot/statistics and reports the real error.
A failed target file can be incomplete; saving is not an atomic replacement.

## Validation and remaining work

Relevant suites are `QiQiMetricsTest`, `QiQiMetricsEtwTest`,
`QiQiMonitorMetricsTest`, `QiQiMonitorMetricsEtwTest`,
`QiQiFocusMetricsEtwTest`, `QiQiInputMetricsEtwTest`, and
`QiQiQueryBenchmarkTest`, plus `QiQiPipelineBenchmarkTest` for end-to-end
engine timing.
They exercise protocol validation, actual ETW field types, real DLL focus events,
decode/queue/aggregation, limits, and lifecycle boundaries. GUI checks are also
part of `QiQiLogMonitorTest`.

The metrics test executable supports `--json-fixtures <existing-directory>` for
independent JSON-parser checks and refuses to overwrite existing fixtures.
Run both architectures sequentially; permission-skipped integration tests are
not passing cross-process acceptance.

The [focus benchmark](../tests/ime/benchmark.ps1) uses an external caller
clock and same-source inert-instrumentation baseline. It measures unchanged focus
handling, not handled keys. Private ETL capture followed by decoding is not a
normal or slow realtime consumer. Setup is in the
[development guide](dev.md#focus-performance-benchmarks).

`QiQiQueryBenchmarkTest` copies fixed Jidian data into a private directory,
records source SHA-256 values and architecture, and emits one JSON report. It
measures exact, prefix-completion, wildcard, reverse-lookup and multi-filter
queries at page size 7 with 10 warmups and 120 samples per path, plus process-cache cold/warm
dictionary loading. Query durations and P50/P95/P99 are reported both with the
metrics provider disabled and with a private ETL metrics capture. Candidate
queries must complete with finite, non-negative work counts; failed/incomplete
samples and each truncation reason are reported separately, not discarded.
The process-cache labels mean only the
in-process mapped-dictionary cache state; they are not an operating-system file
cache flush or a real-host claim.
CTest stores the latest report at
`build\<arch>\tests\ime\query-benchmark.json`; report schema version 3 keeps
`candidate_limit_truncations`, `scan_budget_truncations`, and
`time_budget_truncations` distinct. Direct invocation prints the
same JSON after `[BENCH]`; `--report <path>` additionally writes it atomically.

`QiQiPipelineBenchmarkTest` complements that query-layer report with external
engine timing. It adapts the fixed-input, repeated-sampling and three-round
median method from the
[cxx-ime benchmark report](https://github.com/deanxyuan/cxx-ime/blob/master/docs/benchmark-data.md).
Each fixed synthetic case is measured in `final_key` and `full_typing` modes
at page size 7. The full profile is 500 samples after 100 warmups, repeated for
3 rounds with a 10-second cooldown. The CTest profile retains the 3-round shape
with 120 samples, 10 warmups and no cooldown.

Pipeline reports include per-round P50/P95/P99/max, candidate count and a
checksum; the summary is the median value of each metric across rounds. A
changed candidate count/checksum aborts the run. Reports intentionally contain
case IDs, query-path names and input lengths rather than literal codes or
candidate text. The query benchmark and pipeline benchmark are separate
measurement boundaries: mapped-dictionary query work is not inferred from
engine wall-clock time.

`QiQiInputMemoryBenchmarkTest` adds a separate synthetic STA/UILess host baseline:
actual key callbacks, normal versus withheld edit delivery, snapshot/callback
copies, pending-session and tracked C++ allocation peaks, and process memory
before/after drain and teardown. It compares unhooked/wrapper-only/counter-enabled
processes and private in-process Metrics-on/off captures. Exact key/edit counts,
zero pending sessions after drain, released tracked allocations after teardown,
and decoded metric outcomes are checked before a report is accepted.
`QiQiToolsBenchmarkTest` measures synchronous tool stages, including real queue
loss and preview truncation, rather than visible UI latency. Commands, fixture
sizes, profiles and interpretation limits are in the
[development guide](dev.md#tool-and-input-memory-performance-baselines).

These baselines use private-registry configuration rather than the production
Broker cache. Their absolute timings are not production input-latency claims;
process private/working-set changes do not prove native leaks or fragmentation.
Outstanding work includes real-host and cross-process scenarios, normal/slow
ETW consumer and repeated-toggle overhead measurement, and any future native
allocation-stack/resource-trend investigation. Synthetic query or mock-host
benchmarks are not stable whole-pipeline budgets or real-host certification.
Never discard slow samples, change denominators, or silently sample events to
claim compliance.

## Privacy and maintenance

Record only timings, counters, finite state, actual errors, build/architecture,
and capture-local correlation. Do not record text, codes, candidates, key
sequences, clipboard contents, titles, URLs, dictionary paths, or raw pointers.
Explicit capture can still reveal activity timing; review data before sharing.

Use the existing provider, permissions flow, and input-access policy. Do not
elevate tested hosts, bypass [restricted input](restricted.md), or add sampling
threads inside the IME. When extending metrics, update protocol/decoder,
aggregation, GUI/export semantics, and focused tests together.
