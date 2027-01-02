# Development Guide

This guide covers building, testing, diagnostics, and release preparation.
For installing released binaries, see the [installation guide](install.md).
Release-specific changes and validation results belong in the
[release notes](release-notes.md), not in this workflow guide.

## Prerequisites

Use a Windows x64 development machine to build both architectures.

| Tool | Requirement |
| --- | --- |
| Visual Studio | The presets use VS 2026 with Desktop development with C++, x64/x86 MSVC tools, and CppCoreCheck. Other generators require separate compatibility validation. |
| Windows SDK | Headers and libraries for TSF, Direct2D, and DirectWrite; SDK 10.0.22621.0 or newer. |
| SDK Debugging Tools | Both `Debuggers\x64\cdb.exe` and `Debuggers\x86\cdb.exe`. CMake requires the debugger matching each test architecture. SDK headers alone are not sufficient. |
| CMake | 4.4.4 or newer. |
| vcpkg | The bundled Visual Studio installation or a checkout selected by `VCPKG_ROOT`. Manifest mode provides Microsoft GSL, nlohmann-json, and miniz. |
| PowerShell | Windows PowerShell 5.1 or PowerShell 7+. Cloud lint installs PSScriptAnalyzer on the runner; local lint is not part of this repository's workflow. |
| JavaScript tests | Node.js 22+ for the CI report and website tests; npm, Chromium and the locked Playwright dependencies in `tests/site` for browser checks. The production website needs no dependency installation or compilation. |
| Packaging only | .NET SDK 8.0+ and WiX CLI v4/v7+. WiX 7 requires accepting its EULA. |

The project requests C++26 draft mode through `/std:c++latest`; this is not a
claim of complete C++26 support. Release binaries statically link the MSVC runtime.

## Repository layout

| Location | Responsibility |
| --- | --- |
| [src/common](../src/common) | Configuration, files, RAII wrappers, logging, metrics, and shared UI helpers. |
| [src/ime/engine](../src/ime/engine), [src/ime/fsm](../src/ime/fsm) | Dictionaries, input state, and key dispatch. |
| [src/ime/comp](../src/ime/comp) | Composition state, edit/cleanup protocols, presentation, and layout. |
| [src/ime/svc](../src/ime/svc) | COM service, key coordination, context access, and lifecycle adapters. |
| [src/ime/tsf](../src/ime/tsf), [src/ime/ui](../src/ime/ui) | TSF registration/helpers and native windows. |
| [src/tools](../src/tools) | Standalone settings, dictionary manager, and log monitor. |
| [tests](../tests) | Tests mirroring production modules, plus installer and script checks. |
| [site](../site), [tests/site](../tests/site) | Static bilingual website, Node checks, and Chromium browser regressions. |
| [scripts](../scripts), [installer](../installer) | Build, lint, registration, and release packaging. |
| [data](../data), [licenses](../licenses) | Bundled dictionaries/assets and third-party license texts. |

`src\common` is organized by responsibility rather than by one directory per
target. Keep configuration in `config\`, appearance and skin data in
`appearance\`, Win32 and Broker helpers in `platform\`, journals/snapshots in
`sync\`, backup/ZIP/import formats in `storage\`, diagnostics in `log\`, shared
presentation code in `ui\`, and header-only utilities/version templates in
`support\`. The root [CMakeLists.txt](../src/common/CMakeLists.txt) still owns
all explicit source lists and target dependency rules.

Each module owns its CMake source list. Keep related test suites in short,
thematic files: common tests use `tests\common\core`, dictionary tests use
`tests\ime\engine\dict`, and TSF service tests use [tests/ime/svc](../tests/ime/svc).
TSF mocks live in `tests\ime\tsf\mock`, with `mocks.h` as the aggregate header.
Share helpers through headers; do not include test `.cpp` files.
Use distinct test-entry basenames when a target also compiles the production entry
point (for example `main.cpp` versus `main.cpp`), avoiding collisions in
MSVC module-dependency scan output.
Native dependency boundaries are explicit: `qiqi_cfgmodel` owns configuration
types, defaults, validation, field schema and settings merges; it does not link
UI, logging, registry or Broker code. `qiqi_cfgreg` owns the registry key,
primitive value, transaction, revision/commit trace and `QiQiConfig` read/write
backend; it links the model and log targets, never UI or Broker client code.
`qiqi_skindata` owns skin catalog types, color math and validation without
registry or UI code; `qiqi_skinreg` owns builtin catalog construction plus
registry read/write and snapshot lookup. `qiqi_cfgwire` owns the binary
snapshot/request wire format
and depends on the model, skin data and log targets. `qiqi_cfgproto` lives in
`common/config` and owns the typed write request/receipt wire codec shared by
the client and both Broker endpoints. `qiqi_cfgclient` owns the
cache, route selection, synchronous/asynchronous COM calls, handoff and
callbacks. It depends on wire/registry/skin backends, win and broker control,
but not common or UI. Neither configuration transport target depends on the
common façade. `qiqi_config` is the Load/Save façade and sync-directory
publication coordinator; it depends on the extracted configuration targets
and no longer lives in `qiqi_common`.
`qiqi_win` owns AppContainer capability queries and Win32 file/system helpers;
`qiqi_brokerctrl` owns Broker handoff/process control and Launcher task
coordination. Launcher unit tests inject a task backend per call or per
isolated ConfigStore; the separate acceptance test validates the definition
in Windows Task Scheduler. Both targets depend on log and system libraries,
but not common, UI or storage. `qiqi_paths` owns
default/shared data path resolution and sync-channel naming.
`qiqi_engine` receives directory publishers and a `data::MutationWriter` from
its caller; it does not select configuration routes or call the Broker client.
Pending persistence batches capture their writer so later configuration cannot
reroute already queued work. `qiqi_dictclient` owns complete-backup/configuration
orchestration and the production directory/Broker adapters; only IME/tool
coordinators and their integration tests link it, not Broker Store.
`qiqi_backup` exposes dictionary import metadata in its archive API and links
`qiqi_dictimports` publicly so archive consumers need no separate import dependency.
Data request/result types and writer contracts stay in `datawire.h`; active
client operations and test overrides are declared in `config/dataclient.h`.
Log Monitor metrics and capture code stays below the window and elevation UI
and does not include its headers.
Dependency validation checks transitive paths, including static-library
`LINK_ONLY` edges and explicit build dependencies. The desktop and Low Broker
are independent build targets; consumers that need both (such as the Broker
probe) request both explicitly. Tool test suites may use their own production
module or shared code, but not another tool's implementation or test suite.
Cross-tool tests are declared in [tests/tools](../tests/tools), outside the
per-tool subdirectories. `QiQiDependencyBoundaryTest` exercises these rules
with configure-only fixtures, including valid integration consumers.
Test-only filesystem/hash helpers live in `tests/common/testutil.*` and the
`qiqi_test_support` target, with no Engine, UI or Broker-client dependency.
Input benchmark implementation targets link the IME's common UI/client adapters,
not the standalone Settings UI. The skin collection explicitly adds its Settings
UI integration dependency; its dedicated CTest entry and shared runner are
unchanged. Settings window geometry is tested in Settings, not the status-bar
suite. ChangeSync/AppContainer and Broker client/store tests remain deliberate
cross-module integration consumers rather than reusable lower-level fixtures.
After test targets are registered, configuration also rejects production targets
that reach any test target through link or explicit build dependencies.
The TSF/skin runner establishes the shared private configuration environment
before COM, disables automatic activation of the installed IME, and intercepts
standalone TSF broadcasts locally. A Broker started with an isolated
`--store-subkey` also suppresses desktop broadcasts; it must not activate the
installed TIP while validating private data. Production standalone broadcasts
still increment the global configuration compartment, but initialize TSF on
the notification thread with `TF_TMAE_NOACTIVATETIP` and
`TF_TMAE_NOACTIVATEKEYBOARDLAYOUT`. Activating the installed TIP in the Broker
while broadcasting can crash the Broker and break a pending RPC call.
`QiQiComModuleLifetimeTest` checks a real increment on a fresh MTA thread
using an isolated compartment GUID and verifies the installed IME is not
loaded. It does not certify broadcast delivery to real desktop hosts.
Popup test actions wait for a visible menu rather than assuming a timer cannot
run during font/window initialization.
The skin registry target owns AppContainer registry ACL refresh for config and
skin keys. `qiqi_log` owns logger, metrics and trace output. `qiqi_ui` owns
shared Win32 controls, window utilities and theme
implementation and links the concrete config, skin, backup, log and Win32
targets. The engine and Broker Store must
not link `qiqi_ui`. IME, Settings, Dictionary Manager, Log Monitor, Diag and
their UI tests link it directly. UI, Engine, Broker Store, standalone tools and
tests all link concrete targets directly; the old `qiqi_common` aggregate has
been removed. `qiqi_support` is header-only and supplies shared utility headers
plus generated version includes.
Storage now separates into
`qiqi_changesync`, `qiqi_sharedsnapshot`, `qiqi_cfgjson`, `qiqi_zip`,
`qiqi_backup`, `qiqi_dictimports` and `qiqi_contrast`; none links configuration
client or UI. The IME opens
Settings through the neutral common launch bridge and the standalone EXE.

## Build and test

The vcpkg manifest includes Microsoft GSL, the header-only `nlohmann-json`
parser, and miniz for Deflate ZIP backups. The x64/x86 presets select the
corresponding `windows-static` triplets so miniz and the MSVC runtime are
statically linked; no additional ZIP DLL is deployed.
Configuration transfer reuses `kConfigFields` and `kConfigStringFields`, atomic file writes,
and registry transactions; JSON is an exchange format, not a replacement
configuration store. Keep transferred scalar fields separate from local paths.
Duplicate JSON keys (including escaped spellings) must be rejected before a
parsed object can overwrite them. Tests use isolated registry keys and files;
Settings backup creation exports saved state, while Settings restore applies a
fully validated complete ZIP immediately rather than staging a configuration draft.
The registry sequence is runtime metadata: it is never exported or restored from a
backup; `SaveConfigToRegistryResult` advances the current sequence after a write.

From the repository root, build and test both native architectures sequentially:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1
```

The default configuration is Release. Use `-Config Debug` for Debug.
Both builds finish before either CTest suite starts. When the x64 Broker
cross-architecture test is registered, it uses the x86 build in the same
configuration. If running it separately, build both architectures first.
The command does not create installers unless `-Package` is supplied.
It does not run the website's Node or Chromium tests; those are separate gates.

### Required validation by change scope

Choose tests from the changed behavior and its dependent callers, not just the
language or file extension. Add focused regressions for behavior introduced or
fixed by the change; keep existing assertions and failure diagnostics intact.

| Change | Required validation |
| --- | --- |
| Native C++ source, headers, or embedded resources | Build affected targets and run their CTest suites on x64 and x86, sequentially. Run full native suites for cross-cutting changes or when targeted failures require wider validation. Review C++ quality checks in cloud Nightly Lint, not locally. |
| Installer authoring, build/deployment/release scripts | Run related installer/script fixture tests; review Error-level PSScriptAnalyzer in cloud Nightly Lint. Build/test both architectures when native actions or runtime payloads change. Use isolated fixtures, not a real installation, registration, uninstallation, or user-data deletion. |
| Nightly workflow or report logic | Run the focused Node report tests and synthetic log fixtures below; validate workflow YAML and verify cloud execution and reminder delivery. Do not run local lint. |
| Website source/assets, website tests, release-data generator, or Website workflow | Run the website JavaScript syntax checks, all three Node test files, and the Chromium suite described below. Keep these checks separate from native CTest results. |
| Markdown-only documentation with no behavior or executable examples changed | Check affected links and consistency; no native rebuild or browser run is required. Validate changed executable examples with the relevant tool when feasible. |
| Mixed changes | Run the union of the applicable checks; a passing native suite does not excuse a failing website suite or vice versa. |

For website changes, check both Chinese and English, desktop and mobile layouts,
keyboard navigation, and the JavaScript-disabled fallback. Add regressions for
the affected interactions, storage/clipboard failures, or download metadata
contracts rather than relying only on HTML text checks. Website presentation,
content, screenshots, and download instructions must remain consistent when a
native feature or release contract changes; if that requires site edits, run
the website gates too.

A requested **whole-repository test or coverage run** must include full x64/x86
native suites, website Node tests, Chromium tests, and existing safe
installer/script fixtures. Report each result separately, including skips,
permission limits, unavailable tools, and tests not run. An unavailable tool or
skipped integration test is not a pass. Do not retry until green without
retaining failed attempts and explaining what was checked or changed.
CI path filters do not replace these local change-scope decisions. Native-only
changes do not require browser tests unless they affect the website contract;
website-only changes do not require rebuilding the IME.

For individual architectures:

```powershell
cmake --preset x64
cmake --build --preset x64-release
ctest --preset x64-release --output-on-failure

cmake --preset x86
cmake --build --preset x86-release
ctest --preset x86-release --output-on-failure
```

The x86 preset selects Win32. Debug build presets are also available; run Debug
tests with `ctest --test-dir build\<arch> -C Debug --output-on-failure`.
Outputs are under `build\<arch>\<Config>`: `qiqiime.dll`,
`QiQiIMESettings.exe`, `QiQiIMEDictManager.exe`, and `QiQiIMELogMonitor.exe`,
plus test executables and matching PDBs.

With the Visual Studio generator, sources with the same basename in one target
can collide in MSBuild's module-scan JSON even when their object paths differ.
Give each colliding source a distinct `ModuleDependenciesFile` under `$(IntDir)`
using its `VS_SETTINGS` property so the build no longer reads the shared report.
The TSF UI test target does this for colliding sources, including its Skin
entry point. Keep dependency scanning enabled.

### Focused tests

Build the affected targets, then select tests by name rather than ordinal:

```powershell
cmake --build --preset x64-release --target qiqiime qiqi_tsf_ui_test
ctest --test-dir build\x64 -C Release -R '^QiQi(TsfUi|CompositionLifecycle)Test$' --output-on-failure
```

Repeat with the x86 preset and build directory. Use
`ctest --test-dir build\x64 -C Release -N` to list the current tests.

| Area | CTest names |
| --- | --- |
| Common, synchronization, engine | `QiQiCommonTest`, `QiQiChangeSyncTest`, `QiQiEngineTest`, `QiQiCandidateReplayTest`, `QiQiQueryBenchmarkTest` |
| TSF and composition | `QiQiTsfUiTest`, `QiQiCompositionLifecycleTest`, `QiQiCapsLockSwitchTest` |
| Desktop tools | `QiQiSettingsTest`, `QiQiSettingsIsolationTest`, `QiQiDictManagerTest`, `QiQiLogMonitorTest`, `QiQiLogMonitorStartupTest`, `QiQiStandaloneToolsTest` |
| Skin catalog, selection, rendering and input preservation | `QiQiSkinTest` |
| Metrics | `QiQiMetricsTest`, `QiQiMonitorMetricsTest` |
| Input-pipeline metrics | `QiQiInputMetricsEtwTest`, `QiQiQueryBenchmarkTest` |
| Synthetic tool and input-memory baselines | `QiQiToolsBenchmarkTest`, `QiQiInputMemoryBenchmarkTest` |
| Installer sources and runtime layout | `QiQiInstallerShortcutsTest`, `QiQiRuntimeArchitectureTest` |
| Installer basic/reduced uninstall consent | `QiQiInstallerActionsTest` |

`QiQiDictManagerTest` isolates the source-selection and model-sync cases in a
private registry key and `LOCALAPPDATA` before loading dictionaries. The
auto-code checks use bundled Jidian regardless of the user's selected dictionary.

`QiQiCommonTest` runs the real logger with a separate ETW provider identity so
an active Log Monitor capture cannot affect its level, keyword, or no-listener
checks. The regression enables the shipping provider in a private test session
while exercising the test provider; neither the installed provider nor any
other process's trace session is modified.

`QiQiModuleCallbackTest` loads a small test DLL and verifies that queued work can run
after the caller releases its own reference, and that the module unloads once
the work returns. IME sound effects use the same lifetime guard: playback runs
on a worker that retains the WAV data, with at most one newer effect pending.

`QiQiCandidateReplayTest` deterministically replays every Jidian and Haifeng
input prefix plus isolated pin/block/promotion/short-code/single-character rules.
Replay keeps the production scan and candidate limits but disables the elapsed
time limit so runner load cannot change the saved candidate list. Interactive
queries keep their time budget.
It compares the results with the versioned JSONL baseline under
`tests\ime\replay\baseline`; normal tests never update it. After an intentional
candidate or dictionary change, review the reported first-choice, exact/short
code, candidate-set, visible-set, and position-movement metrics, then explicitly
run `qiqi_update_candidate_replay_baseline` and commit the generated change:

```powershell
cmake --build --preset x64-release --target qiqi_candidate_replay_test
ctest --test-dir build\x64 -C Release -R '^QiQiCandidateReplayTest$' --output-on-failure
cmake --build --preset x64-release --target qiqi_update_candidate_replay_baseline
```

Replay baseline files are test-only and are not part of installer or release
asset inputs.

`QiQiInputMetricsEtwTest` captures a real mock-host key/query/edit-session/
candidate-presentation/commit/cleanup chain through ETW and verifies parent
operation relationships, real outcomes, candidate work counts and mapped
dictionary cache hits. `QiQiQueryBenchmarkTest` runs the fixed exact,
completion, wildcard, reverse-lookup and multi-filter corpus with metrics off
and a private metrics-enabled ETL capture:

```powershell
ctest --test-dir build\x64 -C Release -R '^QiQi(InputMetricsEtw|QueryBenchmark|PipelineBenchmark)Test$' --output-on-failure
.\build\x64\Release\qiqi_query_benchmark_test.exe --check .\data --report .\build\x64\tests\ime\query-benchmark.json
```

The benchmark prints one `[BENCH]` JSON object containing input SHA-256 values,
architecture, page size 7, cold/warm process-cache loading, P50/P95/P99/max, failure and
incomplete counts, truncations, and the metrics-on/off P95 ratio. It records no
input codes, candidate contents or paths.
CTest writes the same report to
`build\<arch>\tests\ime\query-benchmark.json`; the executable also prints it
as a `[BENCH]` JSON line when run directly.

`QiQiPipelineBenchmarkTest` adds the end-to-end timing boundary used by the
external [cxx-ime benchmark report](https://github.com/deanxyuan/cxx-ime/blob/master/docs/benchmark-data.md):
fixed completion/exact/wildcard/reverse-lookup/multi-filter cases, a page size
of 7, `final_key` (only the last key is timed) and `full_typing` (all keys are
timed). The full profile uses 100 warmups, 500 samples and 3 rounds, with 10
seconds between rounds; the report contains every round and the independent
median of each nearest-rank percentile across rounds.

```powershell
ctest --test-dir build\x64 -C Release -R '^QiQiPipelineBenchmarkTest$' --output-on-failure
.\build\x64\Release\qiqi_pipeline_benchmark_test.exe --benchmark .\data `
    --report .\build\x64\tests\ime\pipeline-benchmark.json
```

`--check` is the quick CTest profile: 10 warmups, 120 samples, 3 rounds and no
cooldown. Both modes reject missing/unstable candidates by count plus a private
synthetic-result checksum. Reports expose only case IDs, path names, input
lengths and aggregate timings—never literal benchmark codes or candidate text.
This is an engine benchmark, not a TSF host or UI certification, and does not
replace `QiQiQueryBenchmarkTest` for query/mapped-dictionary metrics work.
Because the dictionaries, input schemes and timing boundaries differ, borrowed
methodology does not make cxx-ime and QiQiIME numbers directly comparable.

To check the floating status bar and tooltips without the full TSF menu suite,
run `.\build\x64\Release\qiqi_tsf_ui_test.exe --status-bar-tests` (or use `x86`).

`QiQiSettingsTest` runs serially and includes the switch-label checks. To run
just those checks, use `.\build\x64\Release\qiqi_settings_test.exe --toggle-label-tests`
(or use `x86`).
Use `--display-tests` on the same executable to run the visible layout, wheel,
scrollbar, tab-header and footer repaint, and theme/display preview regressions without the
standalone startup scenarios.

Every settings test mode establishes a GUID-named private registry key and
temporary `LOCALAPPDATA` before COM initialization or configuration access.
Like Dictionary Manager tests, it disables IME activation for the test process
and checks that an installed `qiqiime.dll` was not loaded into its UI scenarios.
Standalone configuration notifications use a process-local recording callback,
not the desktop's shared TSF compartment; save/reset tests still verify the
notification count and explicit failure paths without activating installed TIPs.
The runner never relies on the desktop user's Broker snapshot or data paths.
The shared [configuration fixture](../tests/common/configfixture.h) also backs
Dictionary Manager registry isolation. `QiQiSettingsIsolationTest` (or
`qiqi_settings_test --isolation-tests`) verifies nested configuration/data
isolation, cleanup and restoration, and window/save behavior with a conflicting
synthetic cached snapshot. Normal cleanup restores the previous override before
its backing string is destroyed; aborting assertions can leave only test-owned
keys and files, not modified production settings.

`QiQiCapsLockSwitchTest` exercises TSF key callbacks with a private registry
and `LOCALAPPDATA`. It sets thread keyboard state without injecting physical
keys or running the full desktop suite.

The TSF dictionary cases clear thread keyboard state before every simulated key
and restore it after each sequence. This keeps desktop modifiers from turning a
dictionary lookup into a shortcut, even between keys.

Skin-specific catalog, chooser, candidate/menu rendering, and input-preservation
cases run only in **QiQiSkinTest**, not the default Common/Settings/UI collections.
The collection reuses `qiqi_tsf_ui_test --skin-tests`, its private lifecycle
registry/LOCALAPPDATA fixture, retained trace logs, and the existing watchdog.
Before starting the native executable, the watchdog verifies all 21 stable
skin IDs, 42 Light/Dark variants, and 546 explicit fields across the design
table, C++ built-ins and UTF-16LE registry template. The native collection then
checks conversion, isolated-registry round trips, malformed/missing data,
denied access, publication rollback, live snapshot refresh, first/last/empty
candidate states, Direct2D/GDI color roles, quick-menu hover/check/disabled/focus
drawing, preview save/cancel boundaries, contrast thresholds, and both
application and Windows high-contrast color paths. It also runs the existing
candidate display, horizontal/vertical layout, DPI/text-scale, long-candidate,
clipping and constrained-scroll regressions with an active skin. Simulated
source-policy and host-relationship cases do not replace separate real-host
records for ordinary editors, system surfaces, restricted inputs or
host-rendered UILess UI.
General configuration-field projections remain in Common and Settings.

```powershell
cmake --build --preset x64-release --target qiqi_tsf_ui_test
ctest --test-dir build\x64 -C Release -R '^QiQiSkinTest$' --parallel 1 --output-on-failure
```

Repeat with the x86 preset/directory. Skin tests still use real owned test windows;
avoid keyboard/mouse interaction during the run. Colors and previews use synthetic
input, not user dictionary contents. Passing this collection does not certify all
real hosts or Narrator speech.

Candidate skin updates copy only an ID and fixed-size palettes, then repaint
without rebuilding the candidate layout. The skin picker passes writable label
copies to the native list view and transfers its context to the HWND only after
window creation succeeds.

`QiQiCandidateInputPaneTest` exercises candidate ownership and touch-keyboard
avoidance with a mock `IFrameworkInputPane`. It covers a keyboard already open
before the first candidate, docked and floating occlusion changes without a new
key, full occlusion and recovery, failed or invalid queries, and a hide during
the COM call. It verifies that no input-pane registration is made.

The owned candidate window samples `Location` on its own message queue before
first showing, then every 150 ms while presentation is still requested. Full
occlusion can hide the window without ending the request. Hiding explicitly,
disabling presentation, or destroying the HWND stops polling and invalidates
pending samples. An unchanged rectangle does not trigger reflow; a failed
sample preserves the last valid rectangle for that presentation. If the first
sample is unavailable, the normal monitor work area is used. The IME does not
register on or move the host window, and does not poll in UILess mode.
An owned popup awaiting this first sample remains eligible for first-key TSF
layout confirmation. Tests that require the window to be visible
wait for the posted sample after the TSF callback returns, dispatching only
the candidate window's queued messages.

The [VS Code A/B record](hosts.md#2026-12-12-vs-code-系统触摸键盘避让复测)
explains why host-window subscription was removed. Repeat the real-host check
with the docked keyboard: select several words, reopen the keyboard, and verify
the host's bottom edge remains visible. Separately, keep the candidate popup
requested without typing and verify that keyboard open/close reflows it. The
mock tests cannot certify the system's real occlusion reporting or host behavior.

Ordinary builds expose the TSF preferred touch-keyboard layout interface, with
no user setting. When queried, the IME requests the built-in Simplified Chinese
optimized layout; it does not force the keyboard to use it or change the Wubi
engine. On Windows 11 build `26300.10188`, the desktop taskbar touch keyboard
showed the classic layout with both QiQi and the unmodified Microsoft SampleIME
in Notepad, without querying either IME's preferred layout. This is a result
for that host and invocation, not a guarantee about other builds. The
`TouchKeyboardLayout` event confirms a caller requested the layout, not that
Windows displayed it.

`QiQiTouchKeyboardLayoutTest` checks the layout response and packet routing. Only
`VK_PACKET` carrying `0xF003`/`0xF004` is treated as a page command; test and
release callbacks consume recognized commands without changing pages. Actual
key down uses the existing page action for the current composition. With no
current composition it consumes the recognized command without editing.
Ordinary Unicode packets are left alone.

In a real host, verify which layout Windows displays, Wubi letters, digit
selection, punctuation, and the keyboard's Chinese/English control. Verify
that a page tap changes one page (including bounds) and does not insert a
private-use character. A queried or displayed layout does not mean the system
keyboard has taken over the candidate window. Preserve TSF UILess negotiation
and test real candidates, selection and commit separately.

Additional ETW test modes appear in the CTest listing. Global ETW integration
tests can return skip code 77 when capture permissions are unavailable; a skip
is not a pass. Private-session ETW tests do not replace global or real-host tests.
Log Monitor integration waits for the synthetic target log itself, not just its
PID appearing in the filter, within a bounded five-second window; exact row and
filter assertions remain required. Its checks report failures before exception
unwinding releases owned ETW sessions and returns a nonzero result. A controlled
capture-mode failure verifies that the failed scope's session disappears while
an independent session remains active. Metrics-only failures report provider
registration, metrics/log enablement, capture generation, and the requested
session/keywords; these observations do not by themselves prove a leaked session.

Run the two architectures sequentially. GUI/TSF suites share desktop and
single-instance state; avoid keyboard/mouse interaction during those tests.
Clipboard fixture acquisition shares a bounded access-denied contention helper
with Log Monitor tests. Expected-denial probes still call `ScopedClipboard`
directly without retry; exhausted setup logs the holder PID/TID without content.
ChangeSync concurrent-writer diagnostics retain completed writes, elapsed time,
lock/revision conflict counts and the last HRESULT. The 30-writes-per-child
assertions and original timeout budgets remain unchanged; a passing rerun does
not explain an earlier deadline failure.
The engine's phrase-frequency persistence test uses a per-run directory and
deletes only the source file to leave an orphaned snapshot and journal. The
next promotion must finish orphan cleanup before creating its journal, then
publish an order that a fresh engine can reload.
Input-time persistence regressions pause the module thread-pool worker and
verify that phrase learning, pin, and delete/block make no Broker call before
Flush while candidate memory changes immediately. They also cover multi-item
batching, retained failures/retry, module destruction, committed-version adoption,
stale dictionary selection, and a drain that outlives destructor/deactivate
without blocking the host. Full-restore tests use `PublishSnapshot` to
force a ChangeSync baseline rotation instead of relying on an unbounded delta.
Settings and Dictionary Manager fixtures set the data-client override to verify
that production-path imports/restores send semantic requests without modifying
the selected file directly; explicit export destinations remain local.
ChangeSync assertions are flushed before exception unwinding so cleanup aborts
cannot hide the original check. Stage, fixture and child-process markers include
PIDs; cleanup failures report the directory, original error category/code and
unwinding state, then probe delete access for remaining entries without deleting
them. Probe errors are separate observations, not the original removal error or
proof of which process owns a conflicting handle. Enumeration failures are also
reported. After child teardown, fixture cleanup retries only
`ERROR_SHARING_VIOLATION`, with 50 ms pauses in a 2-second retry window, to tolerate
temporary locks on copied AppContainer reader executables. Each retry and the
recovery/exhaustion result retain the error codes and elapsed time. Other errors
fail immediately; a persistent conflict still reports the remaining entries and
aborts. Child/writer timeouts and the CTest timeout are unchanged. Regressions
cover a real conflicting file handle released after the first failure, a
conflict held through the retry deadline, and a non-sharing error without retry.
The layout fallback/DPI regression injects a thread-local `GUITHREADINFO`
snapshot while retaining real host-window coordinate conversion and candidate
position assertions. It must not create/destroy the desktop caret or assume
`DestroyCaret` removes another thread's caret from a shared input queue.
The override is restored on scope exit; normal layout queries still read Windows.
First-key positioning regressions cover two independent text-store behaviors:
an old extent that settles after the write session, and a whole-composition
extent that stays stale across repeated queries while the collapsed start
returns the current insertion point. Under top/left/right work areas (including
mixed DPI and negative coordinates), the latter must place the native popup
correctly on the first key, before the queued confirmation runs, without
changing the original range, selection or text. The tests retain stale/current
rectangles and check actual HWND coordinates. Query tests cover clone/collapse
failure, null clone output, reentrant invalidation/replacement, and both ranges'
lifetimes. Existing cases retain one-shot scheduling, native-caret/UILess
exclusion, focus/deactivation/context/composition replacement, abandonment,
request rejection and failed requery checks. Additional cases keep the selection
and extent stale even in the post-edit read, then settle them only when the
first key is released. Test-key-up and direct-key-up paths must both correct the
actual popup without a second input key, duplicate release requests, text writes,
selection changes or altered eaten flags. Release tasks get the same stale
activation/context/composition, abandonment, rejection and failed-requery cases.
Ongoing-layout diagnostic regressions use private current-process ETW to
distinguish active-view and notification-view extents while retaining the same
composition text. A diagnostic view call that reenters focus loss must prevent
further stale queries or window placement.
Focus log IDs are process-wide, not private-capture-local. The focus diagnostics
test derives its first captured ID, checks consecutive IDs and correlates reload
records with them; it must not assume numbering starts at one. Both full and
focused service suites repeat the capture in-process to cover this ordering.
Native TSF fixtures accept a successful `ActivateEx` result with a valid client
ID, including `S_FALSE` when earlier controls already activated the thread.
The restricted-input regression holds a prior activation and checks that
releasing its own nested activation leaves the prior one active. Both successful
activations are balanced with `Deactivate`; real failures retain their HRESULT.
The fixtures still request `TF_TMAE_NOACTIVATETIP` and use private documents
without changing native document focus or the thread's existing activation mode.
These modeled cases do not replace
rechecking the loaded DLL in SearchHost; the captured repeated full-range
failure disproves any assumption that an asynchronous callback alone is enough.
The existing TSF test executable accepts `--candidate-layout-tests` to run the
layout-query/session stages inside the same private registry and `LOCALAPPDATA`
fixture, without unrelated native/Shift tests preceding them. From the repository
root, run `.\build\x64\Release\qiqi_tsf_ui_test.exe --candidate-layout-tests`
(or x86). It retains its own `candidate-layout` log under `test-logs`; it does not
replace a failed full or focused CTest result.
Candidate UI Automation reports root and fragment bounds from the same
conversion: widen the Win32 coordinates before subtracting. A compile-time
check covers the full Win32 coordinate span without creating a huge window.

Candidate popup light-dismiss regressions use a scoped, current-process/thread
WinEvent hook to check native IME show/hide/change ordering and HWND/object/child
identifiers. They cover repeated calls, unchanged and hidden geometry, movement,
layout/DPI resizing, externally destroyed windows, destructor teardown,
presentation-disabled UI and production-presenter negotiation with a mocked
UILess host. The hook is removed before its capture state dies.
Synchronous teardown-subclass regressions release the last external UI owner
during explicit HWND destruction and reenter display/show methods during the
last COM release. Candidate popup teardown, including the UI Automation close
event and provider disconnect, runs before that release drops the final
reference. A UI Automation regression requests providers from the original and
recreated popups, verifies that both HWNDs are destroyed, and holds a reference
acquired during close to verify that deletion waits for it.
COM-object counts must return to their baseline after teardown.
The WinEvent capture constructor uses nonthrowing failure diagnostics. The
teardown subclass retains its native nonthrowing boundary and reports allocation
failures before failing the test; allocation-capable display updates
must not be mislabeled `noexcept`. Monitor overrides are restored from independent
value snapshots, not references to the mutable override storage.
Real SearchHost interaction and taskbar relocation still require host testing;
these notifications do not change caret-coordinate or popup-placement policy.
`QiQiCompositionLifecycleTest` omits standalone UI suites and supplements,
rather than replaces, the full `QiQiTsfUiTest`.

Tests must isolate configuration, files, and owned child processes. Do not run
production registration or data-removal commands as a substitute for tests.
Service input-method-switch and code-completion regressions run inside the
existing lifecycle fixture's private registry key and temporary `LOCALAPPDATA`.
Their entry guards reject the production configuration key before loading or
saving settings. Snapshot/restore of real preferences is not isolation:
`QIQI_TEST_CHECK` aborts on failure, so RAII cleanup cannot restore those values.
Focus metrics and benchmark fixtures redirect `HKEY_CURRENT_USER` to a newly
created disposable key before any configuration access, and use private
`LOCALAPPDATA` directories under the test working directory. Process-wide
redirection isolates both the test executable and the loaded IME DLL; a
module-local configuration-key override alone would not isolate that DLL.
`QiQiFocusEnvironmentTest` verifies both modules against synthetic sentinel
configuration, including failure unwinding, without requiring ETW capture or
native TSF activation. Keep these process-wide fixtures serial.
For manual compatibility checks, use the [host test guide](hosts.md).

The Log Monitor test runner also accepts `--menu-layout` (real popup geometry
after 100/150/200% font changes) and `--desktop` (desktop appearance regression).
Normal unit-test and desktop modes use isolated registry configuration, not
the user's saved preferences. Configuration-save failures report the actual
HRESULT, facility, and code; do not infer their cause from `GetLastError()`
after a bool-returning configuration API.
Dictionary Manager display fixtures use GUID-named keys outside
`Software\QiQiIME`, with explicit private-key permissions and checked teardown.
A read-only test descendant under the real configuration tree can block its
uninstall deletion even by an elevated action. Aborting assertions must leave
only independent disposable keys, not production descendants; historical
orphans require separately authorized, narrowly scoped cleanup.
The common configuration regression verifies that registry-only reads neither
create missing keys nor modify existing DACLs. Default initialization belongs
to `LoadConfig`, not the registry-only read helpers.
Backup-restore success regressions print the conflict mode and the existing
structured result (stage, stored HRESULT, operation counts and refresh failure)
before asserting success. User-word, pin, suppression and phrase-order restore
failures preserve the engine's
channel creation/read/publish HRESULT instead of replacing it with `E_FAIL`;
if channel creation and the existing direct-save fallback both fail, the
original channel-creation error is retained. The boolean promotion API keeps its
existing success/failure behavior. A private `writer.lock` sharing-denial
regression verifies the exact HRESULT, partial-result counts and formatted
message. Restore is not retried as a whole after partially applied changes.
Production file sharing, handle lifetime and retry policies remain unchanged;
access-denied or sharing failures retain their real HRESULT and partial result
rather than being hidden or converted to success.
Independent ZIP validation cases write separate fixtures instead of overwriting
a recently read archive. An explicit locked-destination case still covers
replacement failure. Fixture archive writes report the filename and HRESULT.
The backup fixture uses the existing private, current-process ETW capture for
the whole scenario. Unexpected assertions are flushed before unwinding; the
last 80 low-level events are printed before a nonzero exit, and the failed data
directory is retained. Registry overrides are unwound. This captures failures
in fixture/bundle writes as well as restore itself, without requiring the user
to run Log Monitor or capturing input from other processes.
Reset/final cleanup shares ChangeSync's 2-second, sharing-violation-only cleanup
helper and diagnostics; it never retries a partially applied restore.
`qiqi_dict_manager_test.exe --backup-restore-test` runs this private scenario
without the unrelated GUI suites; it does not replace full-suite validation.
The dictionary-manager runner intercepts standalone configuration-version
notifications before COM initialization and checks that the installed
`qiqiime.dll` is absent before COM teardown. `ImmDisableIME` alone does not stop
an explicit TSF notification from activating the installed TIP, whose separate
module cannot see the test executable's registry override.
Legacy ZIP regressions check a single user-dictionary Broker request for both
Merge and Replace, original pin/block ordering, source-removal protection of
restored overlaps, cross-runtime refresh, and metadata-write failure/retry.
Broker capture also validates real wire encoding. Limit regressions retain
partial per-word results for an oversized word and restore an archive whose
UTF-16 batch exceeds the existing request envelope without adding a new limit.
Operation counts describe the batch; applied/failed entry counts still cover
all staged entries, and failed persistence never counts those entries as saved.
Backup layering is one-way: `qiqi_backup` owns the archive format and strict
parsing; `qiqi_ui` owns shared prompts; `ime/engine/backup` owns `WubiEngine`
execution and custom-primary validation. Common-layer targets must not include
or link `ime`/tool code, and Settings and Dictionary Manager must not include
each other.
Fixture setup also uses the model's HRESULT-preserving phrase-promotion API.
An unexpected initialization failure flushes `FIXTURE-FAIL` with its reset
number, PID, private directory and original HRESULT before exiting with failure; do not
infer the code from `GetLastError()` after a boolean call or retry the reset
until it passes. Model regressions verify normalized successful promotion and
a real `writer.lock` sharing denial without rebuilding the displayed records.
Preserve the failed fixture and logs when an
intermittent failure cannot be reproduced; a later passing run is not a fix.

### Wubi 86 decomposition data

Maintain the `wubi86_split_pilot` table in the
[decomposition workbook](../data/wubi86-decomposition.xlsx). Add rows inside the
named table, preserve the column names, and store codes and taken positions as
text. Mark a row `正确` only after reviewing its roots, order, taken positions,
and explanation. Reset the review status when changing a split.

Use `首三末（仅展示取码字根）` with exactly four known roots in take order
and `1,2,3,末` when the intermediate roots are not recorded. The popup labels
this as a selected-root view rather than showing a numeric last position.
Use `首三末（定义后缀 L）` for a reviewed code-table suffix as in `靥`:
preserve the normal root sequence and positions but encode the last key as
`L`, checked against the code table. The explanation identifies the suffix
rather than claiming a physical `L` root.

In `帐`, `丨:H` is the central vertical of `巾` (stroke 3). The horizontal
and vertical-lift strokes of `长` stay in one `长字横竖提形:A` group, even
when the code skips that group, as in `MHTY` and `IXTY`.
In `噗` and `幞`, keep `丷:U` and `羊下三横一撇形:D` as separate untaken
groups. The final `Y` highlights only `末捺`, not the whole `夫`-shaped
remainder.

Inventory rows without a draft leave the split fields blank. To find drafts
ready for review, filter `复核状态` to `待人工复核` and `规则` to nonblank. Filter
`标注来源` to find a specific generated batch. That label records provenance,
not approval, and is not exported. The optional
`极点核心候选码` and `极点扩展候选码` columns list the character's codes in the
[bundled Jidian dictionaries](../THIRD_PARTY_NOTICES.md#jidian-wubi-dictionaries).
They are reference only, not full/short code classifications, and are not
exported. The default generator validates against the core dictionary, so
extension-only characters remain inventory entries under that default.

`字形规则候选·GB2312 第 2 批` is an offline draft batch for the GB2312 Han
repertoire. It uses [BabelStone IDS](https://github.com/babelstone/IDS/blob/136d715d3cf010e846e21f2bf44a67debf187332/IDS.TXT)
for Mainland glyph structure and
[CC0 stroke-order facts](https://github.com/takushun-wu/han-ideographs-stroke-order/tree/9fda75e04642ea9aec17afa0434c91b2fd6a90df)
to help apply Wubi rules. The resulting full codes were cross-checked against
the bundled Jidian and Haifeng data. A matching code does not prove root
boundaries or their order; the whole batch still needs manual review.

```powershell
.\scripts\generate_wubi86_decomposition.ps1
.\scripts\generate_wubi86_decomposition.ps1 -Check
```

The generator reads the saved cells directly without Excel or query refresh.
It reports the row and column of invalid reviewed data, recomputes each full
code, and checks exact character–code pairs (not just the key) in the Jidian
dictionary by default. The optional `全码核验码表` column accepts blank or
`极点` for the default, or `海峰` for explicitly verified full-code variants.
Short codes are always checked against Jidian. The validation column is not
exported. Rows marked `待人工复核`, `需修正`, `存疑`, or left blank are
omitted; any other unrecognized status is an error. If a confirmed split
yields a full code not listed in Jidian, document what Jidian accepts when
using a verified Haifeng entry; otherwise keep the row `存疑`. Do not
substitute a different code just to export the row. The generator writes
the [decomposition table](../data/wubisplit.tsv) as UTF-8 without
a BOM, using LF line endings. Do not edit the TSV by hand.
`QiQiWubi86DecompositionDataTest` checks reproducibility and invalid inputs.
CMake includes the TSV in the Wubi split section of `data\qiqiime-data.dat`.
ZIP and MSI distribute one runtime data pack for both architectures. The table
is not compiled into the DLL or stored in a `.qdict` file. With decomposition
hints enabled, the IME maps the section read-only and shares the scalar-to-row
index among candidate windows in the host process. Selections use binary
search and decode only the matched row. The reader accepts sections up to
64 MiB with records up to 4 KiB. A missing or invalid file reports an HRESULT
and leaves candidate lookup unchanged. After rebuilding the data pack from
an updated table, restart the host to load it.

#### Stroke annotation and preview

The website's [Wubi breakdown](../site/wubi.html) page loads `data\wubisplit.tsv`
from the deployed checkout, without a second tracked copy. To preview just
this page locally, run `node .\tests\site\server.mjs` and open
`http://127.0.0.1:4173/qiqiime/wubi.html`. Type or paste text to filter to
distinct characters in the table. The first match is selected by default
unless the current character still matches. The status and character pickers
are dimmed when disabled. Filtering stays local; the page
fetches needed single-character outlines from a pinned Hanzi Writer Data
revision with no referrer or credentials. Previously loaded outlines are
reused. The page footer credits the outline projects, their license, and the
decomposition table contributors. No third-party outlines are bundled.

Select a root, then click the strokes in the original character or their
numbered buttons. The swatch and its strokes use the same color, with distinct
colors for all eleven groups in the longest bundled splits. A group can
contain nonconsecutive strokes.
**清除当前字标注** (Clear marks for current character) empties only the selected
character's stroke groups; it leaves the outline, other characters and
previously exported files unchanged. Play or step
through the recorded take order; skipped or unannotated strokes stay gray,
and a last-stroke identifier appears as a label, not an extra stroke.
**播放笔顺** instead writes all `strokes` in source order. It uses each `medians`
centerline to reveal the matching outline. Strokes without a usable
centerline, or when reduced motion is enabled, appear whole in sequence.
Use **返回标注** to stop playback and restore the group colors.
Expand **笔画数据** (Stroke data) to inspect the current character's outline
record, including fields such as `medians` and `radStrokes` when present.
The panel follows the site theme.
Click a stroke or its numbered button to expand the panel, highlight its
zero-based `strokes` and `medians` entries and any matching value in `radStrokes`,
and scroll to the outline entry. This does not change the JSON or the
annotation workflow.
Import and export only the annotation draft JSON. Use **导入标注草稿**
(Import annotation draft) to open the native file picker in the system's language.
Import checks the draft structure before fetching missing outlines (up to four
at a time) and only applies marks after all entries pass validation.
The website and native tool ask before replacing a character's changed,
unexported stroke groups. Cancel to keep the current marks and export them first.
Unchanged groups and edits to other characters do not interrupt import.
Drafts retain the ordered list of characters matched in the tool, including
those not yet opened. Import
opens the first unmarked character in the draft; older drafts use their entry
order. Use **标注状态** (Annotation status) with the text filter and character
picker to find and edit previous marks. A character is marked once at least
one stroke is assigned, and changing its status does not move you away mid-edit.
Draft annotations use 1-based stroke indices and bind to the ordered outline
hash and root/take order. A mismatch rejects normal import. To salvage compatible
marks, choose **恢复草稿副本…** (Recover draft copy…) and select the original JSON.
The website lists the stale characters and downloads `wubi-stroke-draft-recovered.json`.
The copy preserves the whole worklist in order and leaves stale characters
unmarked; it does not modify the input file or the current annotations. Import
the copy to continue editing. Malformed records, duplicate records or stroke
indices, and missing outlines still block recovery.

Export before leaving or switching language. Exporting
neither updates the TSV nor marks a mapping as reviewed. Follow the
outline source's license before redistributing graphics. Run
`node --test tests/site/wubi.test.mjs` for the data-model checks.

#### Native stroke annotator

The normal build includes the Win32/Direct2D annotator. Its executable entry
point is in `main.cpp`; `window.cpp` handles startup and window messages,
`controls.cpp` manages control layout and labels, `worklist.cpp` handles draft
and character loading, and `strokes.cpp` handles annotation and playback.
The tool and its native test link the same `qiqi_wubi_annotator_ui` target.
The executable uses the shared logger with a separate
[annotator ETW provider](log.md#provider-lifecycle); the native test captures
its events privately and runs them through the Log Monitor decoder.
To build only the tool:

```powershell
cmake --build --preset x64-release --target QiQiIMEWubiAnnotator
.\build\x64\Release\QiQiIMEWubiAnnotator.exe
```

The tool reads the same Wubi split section of `data\qiqiime-data.dat` as the IME.
The source `data\wubisplit.tsv` still feeds the website. No folder setup is
required. For glyphs it first uses any prepared outline files under
`build\<architecture>\data\hanzi-writer` and cached files under
`%LOCALAPPDATA%\QiQiIME\stroke-data\<revision>`. Missing outlines are fetched
by character from the [pinned Hanzi Writer Data tree](https://github.com/chanind/hanzi-writer-data/tree/68d10a4b21150cae5e1ebbd223eed289cf32d90c)
over HTTPS, validated and cached for offline use. The tool does not upload
filter text or drafts. Raw outline JSON files are not bundled; keep the
upstream `ARPHICPL.TXT` with local copies from the source archive.
The runtime ZIP and MSI include the annotator, and the MSI adds a shortcut in
the **QiQi** Start menu folder. Matching x64 and x86 PDBs are in the separate
symbols ZIP. Local drafts and cached outlines are not packaged. The annotator
does not change IME settings.

The window is titled **字根标注工具** in Chinese and **glyph annotator** in English.
It follows the saved **Interface language** in QiQi Settings and refreshes
when it changes, without reloading or modifying the draft.
Click the title-bar icon or press **Alt+Space**, then choose **About...** from
the Windows system menu. The About label follows the annotator language.
The tool icon can be regenerated with
`powershell -NoProfile -File .\scripts\generate_monitor_icon.ps1 -WubiAnnotatorOnly`.

At startup, the normal x64 and x86 builds load the repository's
`data\wubi-stroke-draft.json` if present. If it is absent, the tool checks
for the same file next to its runtime `wubisplit.tsv`; with neither file it
starts with an empty draft. A file that cannot be read or validated is
reported, not replaced. In draft order, startup selects the first partially
marked character, otherwise the first unmarked character, otherwise the first
complete character. The status filter switches to match. The name of the last
loaded or exported draft appears next to the draft buttons.

Paste characters into **Find characters**, or click **Add unmarked** to append
up to 20 characters from the GB2312 table in table order. Each click skips
characters already in the worklist or with any marks. After adding characters,
the tool clears the search, switches the status filter to **Unmarked**, and
selects the first new character.
This only queues work: no strokes are assigned, and outlines are loaded only
when needed. The new characters are included when exporting the draft.

The one-line footer shows the current operation status and separate counts
for **Unmarked**, **Partial**, **Complete**, and **Total**. The counts cover
the whole GB2312 table, including characters not in the worklist. Adding
characters to the worklist or changing filters does not change the counts.
After reading a draft, the status shows how many of its entries have passed
validation. It reports a download only when the current outline is missing
from both the local files and the cache. Selecting a character also shows
when its outline must be downloaded.

Use **Partially marked** to find entries with missing root groups or
unassigned strokes. The selected character's details name the empty groups
by their position and list the missing stroke numbers. **Complete** shows
the characters eligible for graphical export; **Any marks** includes both
partial and complete entries. Every listed root needs a stroke. Unless the
split is marked **Selected roots only**, every stroke must also belong to a
group. The annotator and glyph exporter use the same check. Completeness is
not a review of the split, and incomplete drafts can still be saved.

In **Wubi root groups**, each row shows the root, its stroke count, and the
matching color on the glyph. The shared palette gives distinct colors to all
groups in the bundled table, including characters with eleven groups.
In editing mode, selecting a group outlines its assigned strokes on the canvas.
An empty group has no strokes to highlight.
Scroll if there are more than four groups. Select a group, then click a stroke or its number.
While editing on the canvas, right-click to select the next group and
middle-click to select the previous group. The list scrolls to show the group
and keeps the following row visible when there is one.
Navigation includes groups not used for coding and stops at the first or last
group without changing any marks.
The annotation cursor has a borderless crosshair at the click point and a
numbered badge, both in the active group's color. Playback and High Contrast
use the system cursor.
Marking or removing individual strokes keeps the group's selection and scroll position.
**Clear marks for current character** selects the first group and scrolls back to it.
Click the stroke again in the same group to remove it. To move it, select
another group and click the same stroke. The most recently assigned stroke
has a thicker outline in the selected group and an asterisk on its number.
These markers are not saved.
The raw stroke pane highlights the corresponding entries. Both take-order and
handwriting playback use the current glyph's cached Direct2D paths.
During or after playback, press **Esc**, choose **Return to annotation**, or
click the canvas to resume editing the same character and root group. These
actions do not assign a stroke.
Import and export use the website's version 1 draft
format with the same outline SHA-256, 1-based indices and root/take order.
The native tool exports the `characters` array on one line and keeps
`entries` indented. It still imports drafts with a multiline character list.
Import validates all entries before changing marks and preserves unrelated marks.
Manual import still uses **All** and selects the first unmarked character in
the imported order, or the first imported character if all have marks.
If root/take order or the outline hash has changed, use **Recover draft copy...**
instead of **Import draft...**. Choose **Show stale characters** to see which
entries will be omitted, then **Save recovered copy...** to a new filename.
The copy preserves the ordered worklist and all compatible marks, and does not
change the original draft or the current work. As on the website, invalid data
or missing outlines still stop recovery. Import the copy to resume annotation.
A `*` at the end of the window title indicates changes not yet exported.
Only a successful export clears the marker; canceling or failing to export
leaves it in place. The tool does not save annotations automatically.
Export to the default path to resume from the new draft on the next launch.

`QiQiWubiAnnotationTest` verifies native geometry, including overlapping stroke
hit tests, discarding old hit regions on glyph changes, and whole-stroke
playback when a centerline is missing. It covers startup draft loading,
draft round trips and recovery, batch addition, the one-line progress display,
and root selection, reassignment, removal, and reset to the first group when clearing all marks.
It also checks that switching to two
root groups redraws the status text after layout without copying old pixels,
that playback hides the asterisk, and that a refresh rewrites only the stroke
numbers whose asterisk changes. The test also checks annotator log messages,
export failure HRESULTs, and the absence of paths and user input. The separate
`QiQiWubiAnnotatorEtwDecodeTest` feeds real annotator startup records from a
private ETW session through the production Log Monitor decoder.
`QiQiWubiAnnotatorEtwRealtimeTest` verifies that the Log Monitor subscribes to
the annotator provider and receives startup logs from another process. Only
the real-time test is skipped when global ETW permissions are unavailable.
To additionally check all 6,763 outlines and time actual draft imports, run
`.\build\x64\Release\qiqi_wubi_annotation_test.exe .\build\x64\data\wubisplit.tsv .\build\x64\data\hanzi-writer`
followed by any draft paths to validate.

#### Offline glyphs in the candidate window

The IME and the annotator share the split reader and stroke geometry in
`common`. Neither links to the other. The IME does not read annotation drafts,
download outlines, or need the annotator installed.

`.\scripts\build_all.ps1 -Package` generates the pack once from the x64
build's bundled split table and `data\wubi-stroke-draft.json`. It uses
prepared outlines under `build\x64\data\hanzi-writer`, or downloads the
pinned Hanzi Writer Data archive on the first packaging run. It checks the
upstream license byte-for-byte before using the outlines. To generate only
the glyph pack after configuring and building x64:

```powershell
.\scripts\build_wubi_glyph_pack.ps1 -BuildDirectory .\build\x64
```

The exporter validates the draft against the outlines and skips incomplete
glyphs. `QWGP` v2 embeds a dated Arphic modification notice before the
sorted scalar index. The pack still carries the split table fingerprint and
the records with shapes, root ownership, and verified key steps. The IME
also accepts older v1 development packs.
Native CI runs that same exporter when the repository draft or decomposition
table changes. It caches the pinned upstream outlines by revision and builds
the glyph pack only, not an MSI.

The MSI and runtime ZIP carry one `data\wubiglyphs.dat` for both architectures,
beside `qiqiime-data.dat`, and the unaltered `licenses\ARPHICPL.TXT`.
Raw outlines and local caches are not part of the packages. Ordinary builds
and installation do not download outline data.

To check the feature in a real host, restart the host with the current test
build. Enable **Show Wubi splits (GB2312 characters only)**
and then **Include graphics and keys in Wubi split hints** in the candidate
window settings. Both default to off. Disabling the parent disables the
child without clearing its saved choice.

- If the pack includes `双`, highlight it with `cc`, then type `y`. The two
  `C` steps highlight the two roots in order. The identifier row includes its
  key in the label (for example, **末笔识别码：Y**); typing `Y` highlights only
  the identifier keycap. A `z` pinyin lookup shows the same glyph without
  key-by-key highlighting. Candidate lookup and commits are unchanged.
- Try light, dark, and high-contrast modes, then a different skin. A missing
  pack or glyph, insufficient room, or GDI rendering falls back to the text
  hint. Host-owned UI does not show the graphic.
- In Log Monitor, filter the UI category for `WubiGraphic::`. A successful
  load emits one info entry per load; failures report the operation and
  actual HRESULT without printing the candidate, typed keys, or file path.
  An unannotated character is normal and does not emit a warning.

`QiQiWubiGlyphPreviewTest` runs on both architectures in CI. It uses a
private fixture pack to check key steps, repeated keys, theme colors,
highlighting, and the text fallback. It writes one trace per run to
`build\<arch>\tests\ime\test-logs`.

### TSF hang diagnostics

CTest launches the full and focused TSF suites through
[watchdog.ps1](../tests/ime/watchdog.ps1):

- Each run retains independent phase and `CASE-BEGIN`/`CASE-END` logs. Under
  CTest they are in `build\<arch>\tests\ime\test-logs`; direct EXE runs use the
  current working directory's `test-logs`. Files are not automatically deleted
  or overwritten.
- A new `CASE-END` resets the progress timer. After 60 seconds without completion,
  the watchdog captures a full dump using the matching-architecture SDK debugger.
- The full child test has a 120-second execution limit and CTest reserves 180
  seconds for execution and diagnostics. Focused and skin children retain the
  90-second limit, with 150-second CTest budgets. The manual diagnostic probe
  also retains 90 seconds but has no CTest budget. The 60-second inactivity
  rule still captures a dump as soon as progress stops; the longer full budget
  accommodates transiently slow but continuously progressing desktop suites.
  Do not override these budgets with `--timeout 90`.
- Dumps retain matching Release EXE/PDB copies, debugger commands, stdout/stderr,
  and offline analysis. Never use an unrelated or Debug PDB for a Release dump.
- Direct EXE runs retain test logs but have no watchdog. To test the watchdog,
  use the script's `-Mode probe`, which deliberately hangs and exits unsuccessfully;
  never launch `--test-hang-diagnostics-probe` directly.

Preserve failure evidence before deleting build directories. Dumps can contain
sensitive process memory: keep them local and review them before sharing.
See the [logging guide](log.md#test-hang-diagnostics) for interpretation.
Modal UI tests use `CheckQuitMessage` to dispatch pending messages before
asserting the forwarded `WM_QUIT` exit code. A filtered peek alone can miss the
synthetic quit message while posted messages are still pending.

## Code quality and lint

- Follow the C++ Core Guidelines and existing GSL/RAII helpers: `ComPtr`,
  `ScopedHandle`, `gsl::finally`, `gsl::not_null`, and `std::span`.
- Check Win32 or serialized values before narrowing them. Use `gsl::narrow_cast`
  after a range check or when a documented bound guarantees the value fits.
  Use `std::to_underlying` for enum output. Do not use `narrow_cast` as a check,
  or replace intentional pointer, floating-point, or bit-pattern conversions with it.
- Reuse common configuration, file, window, and command-UI helpers rather than
  copying implementations. Preserve ownership and destruction order across
  reentrant host callbacks; see the [composition contracts](composition.md).
- Add focused regressions for changed behavior and failure paths. Do not weaken
  assertions, production timing, or small-screen/DPI checks to make tests pass.
- Preserve SPDX headers and third-party notices. Licensing and dictionary
  provenance are documented in [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).

Do not run lint locally. Push/PR [CI](../.github/workflows/ci.yml) retains
both native builds and unit tests; the expensive analysis runs separately in
[Nightly Lint](../.github/workflows/nightly-lint.yml):

- Daily **03:30 Asia/Shanghai (UTC+8)**: analyze the default branch on Windows
  for **x64 and x86**. The workflow can also be started in GitHub Actions with
  `task: lint`; no installer is built and unit tests are not rerun by this job.
- Each architecture retains configure output, full compiler output, lint
  transcript, findings and a result JSON as downloadable Actions artifacts
  for **14 days**, including failed checks. Setup failures can leave some logs
  absent; the step outcomes and Actions job logs identify the failure.
- Daily **08:30 UTC+8**: post an `@cloudfyy` reminder in
  [Nightly lint reports (#1)](https://github.com/cloudfyy/qiqiime/issues/1).
  The comment links today's run and reports both architectures. Missing,
  unfinished, cancelled or failed checks are never reported as a pass.
  Manual `task: remind` updates the same day's bot comment instead of duplicating
  it. Close the tracking issue to pause comments; reopen it to resume.
- GitHub schedules can be delayed. Notification delivery depends on the user's
  GitHub mention/notification settings, not a local desktop alarm. Public-repo
  schedules may be disabled after 60 days without repository activity; re-enable
  the workflow in Actions if necessary.

[lint.ps1](../scripts/lint.ps1) rebuilds `ALL_BUILD` with CppCoreCheck. Repository
source, test and native installer warnings have a zero baseline, with the existing C26490 and
external-dependency exclusions. Normal compilation also enables `/W4`.

The PowerShell gate checks Error-level PSScriptAnalyzer findings in `scripts`
and `tests`. The nightly job requires a successful PSScriptAnalyzer import;
the script's legacy syntax-only fallback is not accepted as a nightly lint run.
Report logic and synthetic log fixtures can be tested locally without running
a compiler analysis or PSScriptAnalyzer:

```powershell
node --test tests\ci\lintreport.test.mjs
pwsh -NoProfile -File tests\ci\lint.ps1
```

### Coverage across runtimes

Collect coverage when requested or needed to locate meaningful missing tests,
not as a mandatory expensive rerun after every edit. A whole-repository report
must identify the measured production files, architectures, configuration,
revision, test results, and remaining gaps. Publish native executable-line,
JavaScript line/range/function, and PowerShell command metrics separately;
do not combine them into one percentage or claim branch coverage from a
format's placeholder branch rate. List unmeasured files and explain exclusions
instead of counting missing mappings or unimplemented TODO features as covered.

#### Native C++

Use Visual Studio Enterprise's `Microsoft.CodeCoverage.Console` with matching
PDBs and isolated binary copies. Configure the isolated tree with
`-DQIQI_NATIVE_COVERAGE=ON`; this selects `/O1 /Zi /GL-` and
`/PROFILE /INCREMENTAL:NO /LTCG:OFF` without changing production release
flags. Do not instrument installed binaries. Enable child-process collection
when testing tools.

Run coverage tests serially. Include test translation units during collection
when they instantiate production templates; apply the production-source filter
(`src` and native `installer` actions) when reporting.
Optimized native line tables may attribute inlined work to callers. Keep the
boundary-test evidence and disclose unmapped checkpoints rather than claiming
complete helper coverage from a covered caller.
Merge duplicate
static-library lines by source path and line number, and list production files
missing from the report. State the configuration, source revision, and measured
scope. Line coverage is not branch coverage or real-host certification.
Verify that instrumentation restores the original binaries/PDBs, and never
package instrumented outputs.

Allow the native coverage collector to finish even when its child test fails:
retain the test's exit status and stderr, then verify every original binary
and PDB. If collection is interrupted, use the official `uninstrument`
command on only the isolated copies and compare with the saved hashes before
reusing that tree. A later successful rerun does not erase the earlier failure.

#### Website and PowerShell

The site tests can collect local V8 evidence without new packages:

```powershell
node --test --experimental-test-coverage tests\site\site.test.mjs tests\site\release.test.mjs tests\site\appearance.test.mjs tests\site\wubi.test.mjs
$previousCoverageDirectory = $env:QIQI_SITE_COVERAGE_DIR
$env:QIQI_SITE_COVERAGE_DIR = Join-Path $env:TEMP "qiqi-site-coverage"
Push-Location tests\site
try { npm run test:browser } finally {
    Pop-Location
    $env:QIQI_SITE_COVERAGE_DIR = $previousCoverageDirectory
}
```

The optional browser fixture records Chromium JavaScript ranges per test and
does not enable the debugger in JavaScript-disabled contexts. Navigation can
limit attribution of callbacks from earlier documents; retain behavior
assertions and do not equate V8 ranges with native line or branch coverage.
Pester coverage of safe PowerShell fixtures is command coverage, a separate
metric. Do not execute real registration, installation, uninstallation or
data removal merely to increase coverage.

### Tool and input-memory performance baselines

These separate executables exercise production operations with synthetic data,
private registry/`LOCALAPPDATA` configuration, and local notification interception.
They never load the installed IME or inspect personal dictionaries. Build and
check them with:

```powershell
cmake --build --preset x64-release --target qiqi_tools_benchmark qiqi_input_memory_baseline qiqi_input_memory_benchmark --parallel 2
ctest --test-dir build\x64 -C Release -R '^QiQi(ToolsBenchmarkTest|InputMemoryBenchmarkTest)$' --output-on-failure
```

For the full measurement profiles, run the two commands sequentially:

```powershell
.\build\x64\Release\qiqi_tools_benchmark.exe --benchmark `
    --report .\build\x64\tests\tools\tools-benchmark.json
pwsh -NoLogo -NoProfile -File .\tests\ime\benchmark\memory.ps1 `
    -BaselineExecutable .\build\x64\Release\qiqi_input_memory_baseline.exe `
    -InstrumentedExecutable .\build\x64\Release\qiqi_input_memory_benchmark.exe `
    -Profile benchmark -Output .\build\x64\tests\ime\input-memory.json
```

Repeat with the x86 preset and paths. Keep timing runs sequential and separate
from builds.
Save a separate report path when retaining multiple runs. Reports include
architecture, compiler/Windows version, executable and fixture SHA-256 values,
sample counts, and empirical nearest-rank P50/P95/P99/max; there is no timing
pass/fail threshold on a shared machine.

The tool benchmark uses hidden native HWNDs, English/light/100% text scale, and
1,000 dictionary records. It measures actual dictionary/monitor search and list
rebuilds, queue consumption, TraceDepth, message previews, settings worker
validation, and ZIP export/restore. Saturation checks the default 2,000-record
queue cap, 48 evictions from 2,048 submitted events, and the 256-event drain
budget. Previews must truncate all 1,000 long messages at the actual 1,024-character
limit. Modern ZIP restore uses 1,000 entries with valid source metadata; a
separately labelled legacy ZIP case uses only 8 entries without metadata.
These are different workloads, not equal-scale ZIP comparisons. The synchronous
stage boundary excludes debounce delay, timer cadence, visible painting, and
interactive/real-host acceptance.

Tools and snapshot-copy checks use 2 warmups and 16 samples; full profiles use
10 warmups and 120 samples per round for 3 rounds, pooled for percentiles.
Input delivery cases instead use 64 query/cancel cycles (128 keys) in checks or
512 cycles (1,024 keys) in full profiles. They measure actual service key
callbacks, deferred edits, enqueue-to-edit delay, pending-session peaks, requeues,
and heap observations before enqueue, after enqueue/drain, and after teardown.
Snapshot-copy cases construct/capture/destroy actual `CompositionEditTask` and
`LambdaEditSession` objects with fixed synthetic candidate payloads.
A synthetic key that is not handled aborts the run with finite phase/index,
pending-queue, mock-context/HRESULT, clean/current modifier and CapsLock state,
plus lifecycle, Chinese-mode and engine transition diagnostics. These diagnostics
contain no input text or candidate content. It is not retried or silently excluded
from the sample count.

The input script compares an unhooked executable, an allocation-wrapper executable
with counters disabled, and the same wrapper with counters enabled, each with
Metrics on/off. Its combined JSON embeds both child reports and P95 overhead
ratios; an unavailable private in-process ETW capture returns 77, not a pass.
Tracked bytes are requested C++ `new`/`new[]` payloads on the benchmark thread
(including later frees on other threads), excluding wrapper headers and
native/COM/CRT allocations. Disabled counters are `null`, not zero allocation
claims. Process private/working-set observations alone cannot attribute a
residual to leaks, native allocator caches, or fragmentation.

Both benchmarks use a private-registry configuration route, not the production
Broker cache; absolute times include fixture configuration reads. Warm process/file
caches and fixed execution order can affect ratios. Keep all slow samples and
reported loss/truncation counts, and do not infer production input latency,
real-host retention, or a leak guarantee from these isolated measurements.

### Focus performance benchmarks

The [focus benchmark script](../tests/ime/benchmark.ps1) is intentionally
outside regular CTest. After building normal x64 Release outputs, create a
same-source comparison build using the already installed dependencies:

```powershell
cmake -S . -B build\metrics-baseline\x64 -G "Visual Studio 18 2026" -A x64 -DQIQI_METRICS_BENCHMARK_BASELINE=ON -DVCPKG_TARGET_TRIPLET=x64-windows-static -DVCPKG_INSTALLED_DIR="$PWD\build\x64\vcpkg_installed" -DVCPKG_MANIFEST_INSTALL=OFF
cmake --build build\metrics-baseline\x64 --config Release --target qiqiime
.\tests\ime\benchmark.ps1 -TestExecutable .\build\x64\Release\qiqi_tsf_ui_test.exe -BaselineDll .\build\metrics-baseline\x64\Release\qiqiime_metrics_baseline.dll -CurrentDll .\build\x64\Release\qiqiime.dll -Output .\focus-benchmark-x64.json
```

For x86, use the corresponding paths, `-A Win32`, and
`-DVCPKG_TARGET_TRIPLET=x86-windows-static`. Use a new output file for
each run. Never install or distribute the `.metrics-baseline` DLL.
Measurement limits and interpretation belong in the [metrics guide](metrics.md).

## Diagnostics

Production diagnostics use local ETW. Capture and filtering instructions are in the
[logging guide](log.md); data-handling boundaries are in the
[privacy policy](../PRIVACY.md).

- Initialize logging explicitly through `EnsureInitialized` outside `DllMain`.
  `InitLogger` also sets the log level. Registration queries and writes must not
  implicitly initialize the provider.
- Logging is module-scoped. `Deactivate` must not shut down the provider shared
  by other IME instances. Shut it down only after callers have stopped.
- Record the operation and actual failure code. Use `log::CheckHResult` for
  HRESULTs; do not classify `S_FALSE` or `TF_S_ASYNC` as failures.
- Capture `GetLastError` immediately only when the API documents that contract.
  Registry, ACL, and ETW registration APIs use their directly returned error codes.
  Do not invent codes for APIs without a documented last-error contract.
- Distinguish optional probes and expected fallbacks from final failures.
  Never replace an actual error with silent success or a stale error code.
- Use existing keyword, opcode, and explicit activity-ID helpers for correlation;
  do not alter the host thread's implicit activity ID.
- Never log entered text, passwords, clipboard contents, or dictionary phrases.
  Avoid per-key logging and redact private paths before sharing diagnostics.
- Logging failures must use a nonrecursive fallback; diagnostic formatting must
  not throw across COM/Win32 callback boundaries.

## Versions and release packaging

### Shared desktop appearance

Desktop usage and supported surfaces are documented in
[display and easy reading](accessibility.md); implementation decisions are in the
[desktop plan](desktop-accessibility-plan.md).
`QiQiConfig` plus `kConfigFields`/`kConfigStringFields` are the persistence,
merge and backup field mechanism:

| Backup key | Registry value | Values |
|---|---|---|
| `ui_theme` | `UiTheme` | 0 system (default), 1 light, 2 dark, 3 app high contrast |
| `ui_text_scale` | `UiTextScale` | 0=100% (default), 1=125%, 2=150%, 3=200% |
| `easy_reading` | `EasyReading` | 0 off (default), 1 on |
| `candidate_font_family` | `CandidateFontFamily` (string) | empty/default or a Windows font face up to `LF_FACESIZE - 1` |
| `candidate_font_size` | `CandidateFontSize` | 0 automatic/default or 6-72 points |
| `candidate_font_weight` | `CandidateFontWeight` | 0 automatic/default through 9 black |
| `candidate_font_italic` | `CandidateFontItalic` | 0 upright (default), 1 italic |

`DisplayPreferences` is a value snapshot. `ResolveDisplayAppearance` resolves
Windows high contrast before the selected theme; its palette supplies D2D/GDI
colors including selection foreground/background. Its `SystemThemeSource` argument
selects only the automatic source: candidate popups, their Settings preview,
standalone tools, the floating status bar and its tooltips use App mode.
IME custom quick menus retain Windows mode. Settings caches a separate preview
palette without changing the tool window's preferences. Candidate system-surface
detection and Windows-mode exceptions are deferred; no host probe is added to
the input or paint paths. Both sources preserve explicit Light/Dark/High contrast choices,
and refresh on `WM_SETTINGCHANGE`/`WM_THEMECHANGED`. Use `ScaleDisplayPx` for
text-scaled dimensions, and ordinary DPI-only scaling for minimum DIP targets.
Do not double-apply DPI or change test overrides to set production preferences.
`FluentD2DThemeContext` owns scaled text resources and brushes via existing RAII.
Theme changes refresh cached colors; font-scale changes also rebuild fonts and
layouts. Do not query the registry in each paint call.

Settings reuses the existing controls and bindings across seven categorized tabs.
The native tab control retains its accessible names and arrow-key selection;
its strip and overflow arrows paint with the shared appearance palette.
Ctrl+Tab / Ctrl+Shift+Tab cycle pages. Only active-page controls are visible and
focusable; page scroll offsets and unsaved values survive page/theme/language
changes. Layout measures actual closed combo heights, clips scrolling content
(including owner drawing), follows keyboard focus, and fixes OK/Cancel outside
the page viewport. Labels/fields reflow vertically for narrow or enlarged text.
Combo fields use a fixed, DPI/text-scaled base width and align to the page's
right edge; page size and layout share one row. The layout test fixes window
dimensions for simulated DPI cases, then checks that the Space/Enter combo
still aligns to the right when a smaller work area forces its label above it.
Shortcuts and About are ordinary pages at the right end of the tab strip.
Restore defaults, OK and Cancel share a
fixed footer on every page; narrow/enlarged layouts use two footer rows.
Treat those three as footer controls for painting and focus scrolling.
When switching tabs, position and clip the incoming page before showing it, then
invalidate the footer background and buttons as well as the page. Scrolling
within a page still redraws only its viewport.
Browse and Dictionary Manager sit beside the custom-dictionary radio (below it
when space is insufficient); Browse is enabled only while Custom is selected.
Radio commands explicitly synchronize the checked scheme before updating dependent
controls. Selecting Custom does not open the picker; only Browse does, and OK
still validates the selected file. Extra is visually nested under Jidian Core and
enabled only for that scheme; selecting another dictionary clears its check state.
Restore defaults is the sole reset action and includes display preferences. Disabled
Fluent buttons/toggles use inactive styling as well as native disabled state.
Preview measurement and painting share a horizontal,
wrapping item layout. During scrolling, keep existing window clips until new
positions are installed, disable bitmap copying/redrawing while moving controls,
then invalidate the complete page and children together to avoid stale pixels.
Combo frame drawing also intersects the assigned window region, including
owner-draw/GetDC paths; selection and pointer events invalidate instead of painting
synchronously. Display-preview font changes defer repaint until layout finishes.
Settings static labels are owner-drawn through the parent's viewport clip too,
so scrolled labels cannot paint over the tab strip during text/font updates.
High-contrast disabled Settings buttons/toggles add a localized Unavailable line
and omit the outer border; layout reserves the additional line. Disabled size
items append an inline Unavailable status rather than relying on color alone.
Settings enables `clip_controls_to_dc`: DC render sessions bind only the visible
clip rectangle and translate drawing coordinates without changing layout.
The RAII guard restores the previous transform. This bounds the Direct2D copy
itself; a GDI clip or window region alone is not sufficient. Other Fluent
surfaces retain the default rendering behavior.
Display edits preview locally and remain unsaved until acceptance.
The desktop `easy_reading` field is presented as Comfort mode / 关怀模式.
While enabled, text sizes below 150% are disabled in Settings; loaded legacy
combinations preview at 150% without mutating the bound config before acceptance.
Disabling the mode retains text size. Only the painted switch accepts mouse clicks
for this mode; keyboard activation remains supported. Drawing and hit testing
reuse `FluentToggleBounds`, including the high-contrast fallback.
Preserve baseline/local/external field merging. Candidate measurement, hit testing,
selection and painting share the same rectangles in both D2D and GDI paths.
Do not change engine pagination to accommodate screen space.

The IME runs inside host processes. Use the window-only
`ApplyDisplayThemeToWindow` for these surfaces; do not introduce calls that set a
process-wide preferred app theme and recolor host menus. Host-rendered TSF UI is
outside our appearance control. The independent settings do not yet apply to
all other native tools or dialogs. Add regression cases to the existing common,
settings and TSF/UI runners rather than adding a second UI test framework.

### Version source

[VERSION](../VERSION) is the numeric version source. CMake configuration generates
`build\<arch>\generated\common\version.h` and per-product `version.rc` files
from the shared templates. The IME DLL and all three tools carry the same numeric
version and architecture-specific descriptions.

Display versions add the Git hash captured at configuration, such as
`1.0.7+abcdef0`. Rerun configuration when changing only Git identity; a local
pre-commit build is not a tag build. Keep each binary with its own matching PDB.
Non-Debug builds retain `/Zi` and `/DEBUG:FULL` without disabling optimization.

Only generate release packages when explicitly needed:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1 -Package
```

The default command always runs CTest. For an explicitly requested repeat build
of binaries that were already validated, add `-SkipTests` (also valid with
`-Package`). This only skips CTest execution; it is not a test result, does not
waive a previous failure, and must not be used by CI or normal release builds.

Confirmed filesystem access/sharing or cleanup failures in tests (Win32 5/32)
need not block a requested manual packaging run. Retain the failed test result,
logs and failed fixture, and identify the exception when reporting the package;
do not label the test as passed. This is a reviewed manual workflow exception,
not an automatic waiver in [build_all.ps1](../scripts/build_all.ps1) or CI.
Other build/test failures and installer validation failures remain blocking.

The script first builds and tests both architectures, then stages:

- `QiQiIME-v<version>-win-x64-x86.zip`: runtime binaries, dictionaries, deployment
  scripts, and required documentation/licenses.
- `QiQiIME-v<version>-win-x64-x86-symbols.zip`: matching product PDBs, not test PDBs.
- With WiX available, four MSI files:
  `QiQiIME-v<version>-win-<x64|x86>-<zh-CN|en-US>.msi`.

The installed `data` directory contains three dictionary texts and one
`qiqiime-data.dat`. The build's `qiqi_runtime_data` target packs the seven
unchanged source tables: full code, pinyin, conversion, charset, emoji,
symbols, and Wubi split. The order is part of the QQDP v1 format: three
little-endian 32-bit header fields (magic, version, section count), followed
by seven `(id, offset, length)` entries of three little-endian 32-bit fields
with eight-byte-aligned sections. Both
architectures generate identical bytes and packaging stages only one copy.
Readers share a read-only mapping in each process and validate the section
they use; the original loose files in the build tree support explicit-path
tests and benchmarks, not runtime fallback. `RuntimeDataPack` diagnostics use
the Dictionary keyword and retain the failing HRESULT, with section IDs and
bounds where relevant. They do not include paths or table contents. Drafts
and glyphs stay separate.

Without WiX, ZIP packaging still runs but MSI generation is skipped with a warning.
When MSI files are generated, [packages.ps1](../tests/installer/packages.ps1)
checks their databases for architecture, upgrade/component identity, payload,
shortcuts, and registration order. When adding a [WiX component](../installer/QiQiIME.wxs),
update its expected GUID and payload checks without changing existing component
GUIDs. The shared data pack and license list contribute to the file count.
Ordinary CTest checks sources without creating MSI files; it does not certify real
installation or upgrade behavior.

The MSI embeds `QiQiIMEInstallerActions.dll`, not a runtime installation file.
Interactive uninstall uses one native data-choice page for full/basic/reduced
entry points, followed by MSI progress and a post-commit result. Configuration
and managed dictionary data are independent default-retained choices.
The native choice dialog uses the visible MSI dialog for the matching product
as its owner when present, preserving modal disable/restore and owned-window
stacking instead of forcing a permanently topmost window. Completion messages
format HRESULTs in hexadecimal and include the first failing cleanup operation.
The protected result stores this operation separately from the original HRESULT;
older jobs without that field remain readable and report an unknown operation.
Tests exercise the production ACL validator with private security descriptors,
not only the sandbox path that deliberately bypasses machine ownership checks.
The elevated commit backend validates the initiating `UserSID` and its registered
profile instead of using SYSTEM's or the UAC administrator's Local AppData.
It isolates mapped old caches before scheduling restart deletion and stores
product-specific operational state separately from removable preferences.
The install gate runs before related-product discovery or file/registry changes,
and does not confuse unrelated pending-reboot flags with QiQi cleanup.
The cleanup commit action logs its actual failure without aborting program removal;
the post-`InstallFinalize` action reports incomplete cleanup and fails the final
result without rolling back already committed removal. Never treat MSI rollback
as restoration of deleted user data.

`QiQiInstallerActionsTest` uses an isolated, unregistered MSI fixture and private
filesystem/registry roots. It tests option compatibility, serialization and
UI/upgrade guards, automates the two-choice dialog in Chinese/English, and uses
injected reboot scheduling/boot identity for cleanup and install-gate regressions.
It also loads the real action DLL and calls its UI-only export with the restricted
fixture handle. `MSIOPENPACKAGEFLAGS_IGNOREMACHINESTATE` deliberately forbids
executing DLL actions via `MsiDoAction`; this is not bypassed or counted as a
successful real MSI execution. Settings/full/basic/reduced entry points, elevated
completion and actual reboot deletion still require a dedicated installation host.
Tests must never invoke real HKLM cleanup, reboot scheduling or installed-product
actions. The legacy Settings EXE cleanup remains the separate ZIP path.
Both paths share the managed data/synchronization catalog in
[dictfiles.h](../src/common/support/dictfiles.h), but retain their different
execution privileges and safety policies. Installer MSI records use the SDK's
`PMSIHANDLE` RAII; the nonthrowing failure-reporting boundary uses `gsl::finally`
because the SDK wrapper does not declare its conversions nonthrowing.
Packaging stages the native action DLL and retains its matching PDB alongside
the other symbols. These tests do not certify the actual Windows Settings
uninstall entry point; validate that flow with the newly installed package.

Packaging replaces same-version output paths under `dist`. Preserve any previous
artifacts you need. Do not include test logs, dumps, or instrumented binaries.
For documentation/license payload changes, keep staging, WiX, and installer tests
consistent.

Update the current README references and release notes when changing versions.
The CI & Lint workflow skips push/PR changes limited to Markdown documentation,
the `docs/` directory, or the website's separately tested files. Mixed changes
that include code, build scripts, workflow configuration, or `VERSION` still
run the code checks. Manual CI runs and release-tag validation remain available.
The [Release workflow](../.github/workflows/release.yml) builds, tests, and packages
tagged commits before uploading assets. Pushing a tag is not proof of publication
or code signing; check the workflow and [signing policy](../CODE_SIGNING.md).
Release pages contain download links followed by only the matching version's
section from the release notes. The complete history remains in the repository.
[release_notes.ps1](../scripts/release_notes.ps1) generates this body from the
version, tag, and actual package filenames; missing or duplicate version sections
fail publication rather than including unrelated history.
Both download lists put all MSI installers before ZIP archives, sorting filenames
within each group and preserving the exact attachment names and tagged URLs.
This controls the body links, not GitHub's separate Assets list ordering.
Write the default Chinese notes first and add their translation under
`## English` within the same version section. Release pages show Chinese
downloads and notes by default, with English downloads and notes inside a
collapsed `English` section. Missing or empty translations fail generation.
Both languages include links to the project's standard GitHub Pages overview and
installation page, with `?lang=en` for English. These are live introductory pages;
the existing tag-specific installation guide and history links remain available
for version-specific instructions.

## Project website (GitHub Pages)

The lightweight [website](../site/index.html) has five content pages: overview,
installation, Wubi breakdown, development, and feedback, plus a custom [404 page](../site/404.html).
It has no package dependencies or frontend
compilation step, and does not change the IME's build or release packaging.
Downloads remain on GitHub Releases.
`site/package.json` only declares ES-module syntax for shared JavaScript; the
website itself requires no `npm install`. Browser-test-only dependencies and their
lockfile live separately in `tests/site/` and are never uploaded with `site/`.

Before deploying, the Website workflow reads GitHub's latest stable release and
runs [site_release.mjs](../scripts/site_release.mjs) to generate ignored
`site/release.json`. The installation page shows the actual tag, publication date,
and x64/x86 Chinese/English MSI links from that metadata, not from `VERSION` or
guessed filenames. All four installers must be fully uploaded and match the
release's repository, tag, and version; missing or invalid data fails deployment
instead of publishing broken buttons. The browser independently validates the
metadata. Fetch/validation failures are visible and keep quick-download buttons
hidden; the ordinary official Release links remain usable, including without
JavaScript. Visitors fetch only the static metadata, not the GitHub API.
The same workflow stages the repository's decomposition TSV at the ignored
`site/assets/wubisplit.tsv` path for the Wubi breakdown page. Changes to the
source TSV trigger Website checks and deployment.

Content is Chinese by default. Put English translations on leaf elements using
`data-en` and on accessible labels using `data-en-label`. The shared script selects
English with `?lang=en` and carries it through internal `data-site-link` navigation.
All pages load `site.js` as an ES module; the download module imports its shared
language state and locale, so initialization runs once without ordering-dependent
globals. Keep shared page interactions there rather than adding inline scripts.
It does not store a language preference or collect analytics. Without JavaScript,
the Chinese content and navigation remain usable. Keep ordinary page URLs relative
so the site works under `/qiqiime/`. The 404 page is the exception: its assets and
recovery links must start with `/qiqiime/` because GitHub serves it at the missing
URL, including nested paths. It has no active navigation item, canonical URL, or
automatic redirect, and uses `noindex, follow`.
Detailed technical documentation stays in the
repository rather than being duplicated on the site.

The shared [display module](../site/assets/appearance.js) adds the same bilingual
display controls to every page; do not duplicate them in individual HTML files.
The original light style remains the default. Visitors can choose dark, high
contrast, or system-following colors and 100/125/150/200% text. Easy reading
initially raises smaller text to 150%, enlarges primary targets to at least 44 CSS
pixels, uses single-column layouts, and hides only decorative elements, not
functional content. Text size remains independently adjustable afterward.
The browser's forced-color mode and reduced-motion preference remain authoritative.
Only display preferences are saved in local storage (`qiqi-display-v1`), never
sent to the project. Storage/validation failures show a visible message and keep
the current page usable; the reset button removes only that preference key.
Default Chinese HTML/navigation still work without JavaScript; display controls
require it. Desktop appearance settings are separate and not changed by the site.

Each content page has an absolute production canonical URL, Open Graph summaries,
and a summary-card hint. Canonical and `og:url` values omit language queries;
the homepage canonical is the project root, not `index.html`.
Use `data-en-content` for English metadata, alongside the existing localized title.
English Open Graph titles and descriptions reuse the translated document title
and description instead of carrying duplicate translations. Keep their default
Chinese values in HTML for crawlers and visitors without JavaScript.
English requires JavaScript: crawlers and share previews that do not execute it see
the default Chinese metadata even for `?lang=en`. Do not advertise separate
`hreflang` pages until independently renderable translations exist.
Keep [sitemap.xml](../site/sitemap.xml) in sync with canonical content URLs;
exclude the 404 page and query variants. Each content page links to this sitemap,
which can also be submitted to a search engine's webmaster tools.
No project-level `robots.txt` is provided: crawlers read `/robots.txt` at the
origin root, not `/qiqiime/robots.txt`, and this project deployment does not own
that root.

The overview's software screenshots live in `site/assets/images/`: `candidate.png`,
`settings.png`, and `dict-manager.png`. They are actual application captures, not
the hero's separately labeled illustration. Only unused space below the candidate
window is cropped. Keep screenshots free of personal paths, private entries,
desktop content, and text/EXIF metadata. Use neutral examples, preserve the
displayed UI, and update image dimensions and bilingual captions/accessible link
labels when replacing them. Each image links to its full-size asset without
requiring JavaScript.

The developer page introduces Log Monitor with `log-monitor-zh.png`,
`log-monitor-en.png`, and `log-monitor-permission.png`. Keep its capture and
optional administrator-restart instructions aligned with [the logging guide](log.md):
start with ordinary permissions, elevate only after an ETW permission failure,
and restart capture explicitly in the new window. Use empty or sanitized
diagnostic screenshots; never publish unreviewed captured events.

To check or preview locally with Node.js 22+ and Python 3 available:

```powershell
node --check site\assets\site.js
node --check site\assets\appearance.js
node --check site\assets\downloads.js
node --check site\assets\release-data.js
node --check site\assets\wubi.js
node --check scripts\site_release.mjs
node --test tests\site\site.test.mjs tests\site\release.test.mjs tests\site\appearance.test.mjs tests\site\wubi.test.mjs
gh api repos/cloudfyy/qiqiime/releases/latest | Set-Content -Encoding utf8 "$env:TEMP\qiqi-latest-release.json"
node scripts\site_release.mjs "$env:TEMP\qiqi-latest-release.json" site\release.json
Remove-Item -LiteralPath "$env:TEMP\qiqi-latest-release.json"
Copy-Item -LiteralPath data\wubisplit.tsv -Destination site\assets\wubisplit.tsv
python -m http.server 8000 --bind 127.0.0.1 --directory site
```

Open `http://127.0.0.1:8000/` for the preview; stop the server with Ctrl+C.
This simple server does not emulate GitHub's 404 fallback or `/qiqiime/` mount.
When changing the 404 page, also test a nested missing URL under that mount,
confirm the HTTP status stays 404, and check its assets, both languages, and
recovery links. The actual Pages fallback must be checked after deployment.
Check both languages, mobile navigation, and command-copy success/failure in a
browser when changing site behavior. Also check all four direct MSI links and the
visible failure state when `release.json` is missing or invalid. Generated release
metadata is not committed; regenerate it to preview current downloads locally.

For the automated Chromium checks, use Node.js 22+ and npm from the repository
root. Set up the locked test dependencies and browser on first use, after a
lockfile change, or when the chosen test command reports a missing dependency:

```powershell
npm ci --prefix tests\site
Push-Location tests\site
try { npx playwright install --only-shell chromium } finally { Pop-Location }
```

For subsequent runs, reuse the installed dependencies and browser:

```powershell
npm --prefix tests\site run test:browser
```

Playwright owns the loopback-only test server at `http://127.0.0.1:4173/qiqiime/`,
including nested custom 404 responses and JavaScript MIME types. Do not start it
manually for the test run; an occupied port fails instead of reusing an unrelated
server. It emulates Pages routing, not the actual deployed GitHub service.
Desktop (1440px) and mobile (320px) checks cover both languages, metadata,
navigation, screenshot loading, horizontal overflow, installer URLs and keyboard
order, failed/malformed/invalid/aborted downloads, clipboard success/failure, and
404 keyboard recovery. A JavaScript-disabled check preserves the Chinese fallback.
Release fixtures reuse the static tests' data and the production metadata generator;
tests do not query GitHub or download installers, and block external requests.
Clipboard tests use a stub and never change the real clipboard.
Display checks measure text contrast (at least 7:1 in high-contrast mode), 44px
primary targets in easy reading, and reflow at every supported text size on all
pages. They also cover preference persistence/reset, storage failures, system
color changes, forced colors, keyboard focus, and reduced motion.

The [Website workflow](../.github/workflows/pages.yml) checks site changes on pull
requests and uploads only `site` for deployment after changes reach `main`.
It runs the Chromium suite before generating production metadata or uploading the
website; failed browser checks block deployment. On failure it retains traces and
screenshots from `tests/site/test-results/` as an Actions artifact for seven days.
The separate [CI & Lint workflow](../.github/workflows/ci.yml) skips automatic
runs when all changed paths belong to `site/`, `tests/site/`, `docs/`, the two
root READMEs, `scripts/site_release.mjs`, or the Website workflow itself. Website
checks still run for website source, tests, generator, or workflow changes.
Any other changed path, including native source/tests, build scripts, dependencies,
and CI/Release workflows, retains the full x64/x86 build, tests, and lint.
Mixed changes also run full CI; `workflow_dispatch` always remains available.
Do not require this path-filtered workflow as a PR status check without adding
an always-running gate: a workflow skipped by path filtering can leave a
required check pending.
Before the first deployment, a maintainer must select **Settings → Pages →
Build and deployment → Source: GitHub Actions**. Push the workflow and site, then
check the Website Actions run; it can also be started manually on `main`.
After a successful stable publication, the Release workflow explicitly dispatches
Website on `main` to refresh download metadata. This uses a separate job with only
`actions: write`; normal website checks and IME packaging gain no extra permissions.
The dispatch is necessary because publication using `GITHUB_TOKEN` does not
normally trigger another workflow's release event. Prereleases and package-only
runs do not refresh stable downloads. If a release is created/edited manually or
the refresh dispatch fails, run Website manually on `main`; no rebuilding or
re-uploading installer assets is needed.
The expected public URL is `https://cloudfyy.github.io/qiqiime/`. Do not announce
it as live until the Pages deployment succeeds. GitHub Pages serves static files;
issue submissions and downloads continue to use GitHub.

## Design references

- [Architecture](arch.md): subsystem overview.
- [Composition lifecycle](composition.md): ownership, reentrancy, cleanup, and validation.
- [Logging](log.md) and [metrics](metrics.md): capture, protocols, and measurement limits.
- [Restricted input](restricted.md) and [AppContainer](uwp.md): host and permission boundaries.
- [Host tests](hosts.md): manual procedures and reported results.

Historical implementation batches and old coverage snapshots remain available
in Git history. Do not treat them as current test counts or compatibility claims.
