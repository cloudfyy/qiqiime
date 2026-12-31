# Logging and Troubleshooting

QiQiIME emits ordinary diagnostic logs as local ETW TraceLogging events.
Use `QiQiIMELogMonitor.exe` for interactive capture, or ETW tools for offline
analysis. The monitor does not import ETL files or retained test logs.
For instrumentation rules, see the [development guide](dev.md#diagnostics).

## Command-line diagnostics

`QiQiIMEDiag.exe` is installed with both x64 and x86 packages and is available
from the **QiQi** Start menu. It runs without elevation by default and never
modifies the registry, ACLs, or configuration. Launch it normally to show one
privacy notice and the four independently selectable FTXUI stages:

1. Windows, CPU, memory, architecture/locale, display adapters and monitors,
   per-monitor DPI/scaling, DPI awareness, Chinese fonts, light/dark theme, and
   accessibility states (including Narrator/screen-reader and high contrast).
2. Relevant process names, PIDs, sessions, architecture, and integrity levels.
3. Effective IME configuration, skin/revision state, dictionary-file presence,
   COM registration, and config-key ACL.
4. Broker and DCOM registration, file/registry ACL summaries, live Broker
   integrity and session-object state.

No stage runs until the user selects it. Command lines, dictionary contents,
typed text, host/account names, secrets, process memory, and network data are
excluded. User-profile and Local AppData path roots are redacted. Access-denied
checks retain their real HRESULT instead of triggering automatic elevation or
repair. The Broker stage is passive and does not activate COM or start Broker.

Each run writes a separate directory containing a small `summary.json` and
one file per approved stage: `machine.json`, `processes.json`, `ime.json`, and
`broker.json`. The Broker/DCOM stage additionally writes `dcom.json` so DCOM
registration and policy data is separate from live Broker integrity. Skipped
stages have no data file. The default parent directory is
`%LOCALAPPDATA%\QiQiIME\diagnostics`.

In `machine.json`, `update_build_revision` is the Windows UBR patch/revision
number, `processor_group_count` counts Windows scheduling groups (not CPU
cores), `physical_core_count` counts cores, and `logical_processor_count` counts
hardware threads. One processor group is normal for machines with at most 64
logical processors. CPU cache totals are bytes aggregated by level and may be
rounded differently by Task Manager.

```powershell
.\QiQiIMEDiag.exe
.\QiQiIMEDiag.exe --log-directory C:\Temp\qiqi-diag
.\QiQiIMEDiag.exe --yes --log-directory C:\Temp\qiqi-diag
.\QiQiIMEDiag.exe --language zh-CN
.\QiQiIMEDiag.exe --lang en-US
```

The interface follows the saved IME language by default. Diag reads only that
preference before consent, without starting Broker. `--language` (alias `--lang`)
overrides it with `zh-CN`, `en-US`, or `auto` to follow Windows. The terminal
controls the console font; JSON keys are unchanged.
`--yes` bypasses interactive selection and approves
all four stages; it is for explicit automation, not a silent default.

`--output <directory>` selects an
exact, initially empty run directory. Review the files before sharing them.

## GUI monitor

Build the monitor with:

```powershell
cmake --build --preset x64-release --target QiQiIMELogMonitor
.\build\x64\Release\QiQiIMELogMonitor.exe
```

Use the corresponding x86 paths for that architecture. A monitor can receive
events from either x64 or x86 hosts; its own architecture does not identify the
event source's architecture.

1. Select **IME events**, then **Start capture**. Capture starts with ordinary
   permissions. If ETW reports a permission failure, the monitor offers an
   optional administrator restart; cancellation keeps the original window.
2. Reproduce the problem in the application hosting the IME. Capture needs no
   debugger, receives only events emitted while enabled, and does not replay
   earlier activity.
   To diagnose stroke annotation, start capture before opening or using the
   annotator, then filter the same view by `QiQiIMEWubiAnnotator.exe`.
3. Filter by process name, exact PID, ETW level, category, trace/activity, or message.
   Name/PID lists describe buffered sources, not all running applications.
   Use **Filter by selected trace/activity** to show a save and its related
   cross-process operations, including the Broker and later subscriber refreshes.
4. Select rows to inspect details or copy with `Ctrl+C` / `Ctrl+Insert`.
   Browsing earlier rows or Details pauses automatic following, not capture.
   **Back to latest** or `Ctrl+End` resumes following.
5. **Stop capture** retains existing records. **Clear** clears only the current
   source; it does not stop capture, remove exports, or reset capture loss counts.
6. **Export** saves a filtered snapshot after privacy confirmation. Inspect and
   redact it before sharing. A write failure retains memory records but can leave
   an incomplete target file.

The exported log is not a fixed runtime log file. `C:\temp\qiqi-ime-events.log`
means the user previously selected that destination in the export dialog;
new captures do not move or append to that file unless the user exports there
again. Normal Broker diagnostics remain ETW events. The separate
`%LOCALAPPDATA%\QiQiIME\ConfigBroker\broker-test.log` is created only when the
test-only `QIQI_CONFIG_BROKER_DIAGNOSTIC_LOG` environment switch is enabled.

The original monitor stays open if administrator restart fails. After a successful
restart, the new window preserves the selected UI language (including Follow
Windows) and opens on the original monitor's screen where possible; logs, filters, and capture state are
not transferred. Export first, then restart capture. Do not elevate the tested
application or change user groups/ETW ACLs merely to obtain diagnostics.

The window follows the saved IME language while open unless overridden in its
**Language** menu. **Follow IME setting** clears the override; **System Default
(Auto)** explicitly follows Windows. This affects the monitor UI, not captured
log messages or exports. It also supports system themes, high contrast, and
per-monitor DPI. The log-list/detail splitter is keyboard
accessible with `Tab`, arrow keys, `Home`, and `End`.

### Browsing and automatic following

Capture, list refresh, and automatic following are separate. Scrolling away from
the latest row, selecting events, or focusing Details pauses following while any
running capture continues. Incremental refresh preserves selection and the visible
position for events that remain in the bounded buffer; it does not reserve them
against eviction.

While following is paused, the status shows newly matching events. Use **Back to
latest** or `Ctrl+End` to reveal the latest row and resume following without
restarting a stopped capture or changing filters. This count describes the current
filtered list, not all emitted events or an ETW loss counter.

From the list, `Enter` or `F6` focuses Details; `Esc` or `F6` returns to the list.
The splitter supports keyboard resizing with arrows and `Home` / `End`.
See [tool keyboard and accessibility guidance](accessibility.md#工具键盘与无障碍名称)
for the complete control semantics and validation boundaries.

Operation feedback distinguishes running, success, failure, and partial completion,
including the actual HRESULT and applicable stages/write effects. An export failure
does not clear buffered events or guarantee that no output file was written.

### Metrics capture

Stop capture, select **Metrics view**, then start **Logs + Metrics**.
Starting from IME events or Diagnostics selects **Logs** only. Changing views
during capture does not change the active subscription; stop and restart to
change modes. After an administrator restart, select Metrics again if needed.

During Logs-only capture, the Metrics summary and footer explicitly show
**Metrics capture disabled (Logs only)**. A successful Logs capture startup does
not mean Metrics are enabled; switching views retains any existing statistics.

Metrics have independent instance/metric/outcome/mode filters and cumulative or
recent-60-second windows. Clearing metrics resets statistics, not log records or
capture loss counts; stopping freezes statistics. JSON export contains metrics,
not the hidden log list. See [metrics semantics and export](metrics.md).

### Buffers and monitor diagnostics

| Buffer | Default limit |
| --- | --- |
| Displayed events | 10,000 records / 16 MiB |
| Incoming log queue | 2,000 records / 4 MiB |
| Monitor diagnostic view and queue, each | 512 records / 1 MiB |

Record and byte limits apply independently. They are storage budgets, not process
working-set limits. Inspect ETW event/buffer loss, local eviction, decode errors,
and allocation failures separately.

The 100 ms monitor timer still drains queued records while capture is stopped, so
it is not a capture activity indicator. The footer redraws only when its text
actually changes. `Buffer` reports the bytes retained by the current displayed
buffer; it is not the monitor's process working set. `Local eviction` is the
cumulative number of records that this monitor discarded from its own bounded
buffers to satisfy record/byte limits (an oversized rejected record counts as
one). It is separate from ETW `events/buffers` loss reported by Windows. `Alloc
errors` / `内存分配错误` counts allocation failures while decoding or buffering
ordinary logs and monitor diagnostics; it is not a byte-usage counter. Metrics
allocation failures are reported separately in the Metrics integrity details.
Clearing the visible list does not reset eviction or capture-loss counters.

The monitor's own provider is `QiQiIME.LogMonitor`,
`{6AB897B4-D148-4DF9-8EB7-4790A274951E}`. It reports capture/API failures without
re-emitting collected IME messages. Each window owns a uniquely named session
and stops only that session; a failed stop retains ownership for retry.

## Provider lifecycle

| Item | Value |
| --- | --- |
| IME provider | `QiQiIME.TraceLogging` |
| IME provider GUID | `{8E7B9D31-5A42-4C81-9F11-202610290099}` |
| Broker provider | `QiQiIME.ConfigBroker.TraceLogging` |
| Broker provider GUID | `{8E7B9D31-5A42-4C81-9F11-202610290011}` |
| Launcher provider | `QiQiIME.BrokerLauncher.TraceLogging` |
| Launcher provider GUID | `{8E7B9D31-5A42-4C81-9F11-202610290012}` |
| Stroke annotator provider | `QiQiIME.WubiAnnotator.TraceLogging` |
| Stroke annotator provider GUID | `{EA046D79-3E67-4BE5-8300-6B09930E7F06}` |
| Ordinary payload | `process`, `message`, `trace_id` |
| Event metadata | Time, PID/TID, level, keyword, opcode, activity/related activity |
| Ordinary keywords | `Logs = 0x00FF` |
| Typed metrics keyword | `Metrics = 0x0100` |

Initialize the provider explicitly outside `DllMain`. IME instances in one
module share registration; different processes have independent state.
`Deactivate` does not unregister it. Queries and writes do not initialize it
implicitly. Registration failure may prevent ETW output; inspect the
nonrecursive debugger fallback rather than assuming that no events means success.
ETW write and activity-ID creation failures report their actual API status through
that fallback. Shared last-error RAII preserves the caller's `GetLastError()` even
when failure reporting itself changes the thread's error state.

The DLL runs inside the host, not a separate IME process. Identify the actual
host PID: browsers and Electron applications can have multiple similar processes.
The settings tool is a separate `QiQiIMESettings.exe` process.
Desktop configuration calls use `QiQiIMEConfigBroker.exe`; UWP `lpacCom` reads
use `QiQiIMEConfigBrokerLow.exe`. Both executables use the same Broker ETW
provider and report distinct process names. Client Read/Save/Reset/Publish
calls and Broker Start/Stop events use the same `trace_id`; the Broker
activity is related to the client operation activity. A later subscriber's
snapshot application is related to the last durably committed activity. Trace
metadata contains GUIDs and result revisions, not configuration values, paths,
SIDs, or command lines.
`QiQiIMEBrokerLauncher.exe` uses its own provider and process name. Log Monitor
subscribes to its ordinary diagnostic events in both capture modes; only the IME
provider emits typed Metrics.

`QiQiIMEWubiAnnotator.exe` has its own ordinary-log provider, also collected in
both capture modes. It records startup, data readiness, draft import/export,
outline loading and operation failures. Its diagnostics use operation names,
counts, and actual HRESULTs, not character searches, annotated characters,
draft contents, or paths. No log file is written automatically.

## Capture level and categories

Ordinary logs are ETW-only. Each capture session chooses its event level and
keyword categories; the IME has no separate log-level setting or Off switch.
To obtain detailed events, enable Verbose capture in the monitor or ETW tool.
No registry change or host restart is required.

| Log entry level | ETW mapping |
| --- | --- |
| Trace | Verbose |
| Debug | Verbose |
| Info | Informational |
| Warn | Warning |
| Error | Error |
| Critical | Error |

The former `HKCU\Software\QiQiIME\LogLevel` value is no longer read or saved.
Existing registry values and old backups containing `log_level` are ignored;
they do not affect capture.

Without an enabled ETW subscription, ordinary messages are not formatted or
emitted, even if a debugger is attached. Stop the capture session to stop that
session's collection; other sessions can independently remain active.
Only low-level failures of logging/metrics infrastructure retain emergency
debugger diagnostics, since reporting those through the failing ETW path could
recurse or lose the failure.

Typed metrics retain their separate keyword subscription and are not enabled
by ordinary log capture. Selecting a display category does not enable capture.

<a id="taskbar-input-indicator"></a>

## Taskbar input indicator

For a missing Chinese/English taskbar icon, capture **IME events** at Verbose
level with all ordinary categories enabled. Use a blank input target, record
the host/DLL version, architecture and disappearance time, then reproduce
focus changes, switching to another IME and switching back. Do not collect
real input text or restart shared system processes merely for diagnosis.

Filter messages by `LangBarRegistration` and `LangBarButton::`, keeping the
related `ActivateEx`, `Deactivate` and focus events. Registration records
include `service` and `item` IDs; button records use the same `item` ID.
These IDs are module-local, so also match PID/TID, time and lifecycle activity.

- `stage=query-add` / `stage=add`: interface query and AddItem results,
  including whether local ownership was acquired and activation cancelled.
- `stage=query-remove` / `stage=remove`: interface query and RemoveItem results.
  A failed removal does not prove the host released the item; local callback
  disconnection is separate from successful host removal.
- `GetInfo`, `GetStatus`, `Show`: style, hidden state and visibility requests.
- `AdviseSink`, `UnadviseSink`, `Disconnect`: notification connection lifecycle.
- `OnUpdate`: notification flags, HRESULT and connection state after the call;
  `sink=false, skipped=true` means no notification subscriber, not a successful
  Shell repaint.
- `GetIcon`, `GetText`: whether the host requested the state icon/text and
  whether generation succeeded.
- `OnClick` / `InitMenu`: the click source, screen point and AppContainer state.
  AppContainer right-clicks use a native `TrackPopupMenuEx` menu on the original
  TSF thread; `ShowNativePopupMenu` records owner, command and Win32 error details.
  MMC uses the same native menu for both the taskbar indicator and the floating
  toolbar. The menu uses an enabled window in the same console's owner chain
  (the active dialog, when applicable) rather than a new activatable popup.
  `owner_monitor=true` means the native menu used that window's work area
  and per-monitor DPI; `anchor_adjusted=true` means the original point was
  off that display. The mixed-DPI path disables the opening animation.
  `StatusBarHost(stage=position, ...)` reports the toolbar position and DPI
  on the console's monitor; `MmcStatusBarFocus` distinguishes document focus
  from whether a console on this thread remains in the foreground.
  `StatusBarHost(stage=close, toolbar_destroyed=...)` records
  cleanup of the console-owned toolbar before MMC handles the close itself.
  `MmcPopupOwner` distinguishes owner fallback, a missing console root, and a
  console with no interactive menu owner. `StatusBarHost` also distinguishes
  an unexpected owner from a failed close-hook registration.
  A missing popup should not be inferred from icon/state updates alone.
- Search integration `SetIntegrationStyle` records total, exposed count, page
  size, and current page. Searchbox UI elements expose the same complete
  candidate and page model as ordinary desktop UI, but use host-rendered raw
  candidate strings.

HRESULTs are recorded without replacing the actual failure with a generic
code. A successful AddItem, OnUpdate or GetIcon alone does not prove the Shell
displayed the icon. Compare the sequence with the real taskbar observation;
do not infer cache corruption or fix it by repeatedly removing/adding items
without evidence. The registered brand icon and `Win+Space` list follow a
different path; see the [research and validation plan](input-indicator.md).

For other runtime diagnostics, `LauncherTask` identifies the scheduled-task
operation, failing stage, and HRESULT (or readiness timeout). Settings refresh
logs a failed completion notification and uses its window timer to consume the
result. A result stays pending while the window is busy; a successful refresh
clears a prior skin-catalog failure even if the configuration revision did not
change. Emoji insertion records TSF failure stages and debug skip reasons
without logging the selected content. `DirectCommit::InsertTextAtSelection`
reports insertion failure; `SetCaretAtRangeEnd::Collapse` and `SetSelection`
distinguish failures to advance the caret after text has already been written.

## Offline ETW capture

`logman.exe` is included with Windows. Use a shell with ETW control permission;
the tested application should retain its normal privileges. This example uses a
unique session, subscribes only to ordinary QiQiIME events, and limits the circular
ETL file to 64 MB:

```powershell
$traceDirectory = Join-Path $env:TEMP 'QiQiIME-Traces'
New-Item -ItemType Directory -Path $traceDirectory -Force -ErrorAction Stop | Out-Null
$sessionName = 'QiQiIME-' + [guid]::NewGuid().ToString('N')
$traceFile = Join-Path $traceDirectory ($sessionName + '.etl')
$provider = '{8E7B9D31-5A42-4C81-9F11-202610290099}'
logman create trace $sessionName -p $provider 0x00ff 5 -o $traceFile -f bincirc -max 64 -ets
if ($LASTEXITCODE -ne 0) { throw "ETW capture start failed: $LASTEXITCODE" }
Write-Host "Session: $sessionName"
Write-Host "Output: $traceFile"
```

Reproduce the problem and record the time, application/DLL version, PID, and
architecture. Then stop the owned session in the same shell:

```powershell
logman stop $sessionName -ets
if ($LASTEXITCODE -ne 0) { throw "ETW capture stop failed: $LASTEXITCODE" }
Get-ChildItem -LiteralPath $traceDirectory -Filter "$sessionName*.etl"
```

Always stop the session, even if reproduction fails. If the shell was closed,
use the printed full session name; do not stop another user's or tool's session.
`-ets` operates a live session, not a persistent collector schedule.
ETW level `5` means Verbose, not application Critical. Keyword `0x00FF` excludes
metrics; zero/all-keyword masks can include them. Circular capture overwrites old
events, so stop promptly.
For annotator-only capture, use the annotator provider GUID above instead of
the IME GUID. In WPA select `QiQiIME.WubiAnnotator.TraceLogging`.

### Reading ETL in WPA

Install Windows Performance Analyzer from the Windows ADK Performance Toolkit.
Open the stopped ETL, add **System Activity > Generic Events**, filter Provider
Name to `QiQiIME.TraceLogging`, and inspect payload plus PID/TID/time.
Look at preceding Info/Verbose context as well as Warning/Error events.
These self-describing events need no PDB to decode; source stacks require matching
symbols. ETL is not a plain-text export.

## Diagnosing specific behavior

### Search integration

Start Verbose capture with Lifecycle, Input, and UI categories before activating
the IME in the affected search box. Switch to another IME and back if activation
has already happened; do not restart shared Shell/Search processes. Keep the
`ActivateEx` numeric DLL version (without a Git suffix), host, PID/TID, and flags.
The monitor's own version does not identify the DLL loaded by the search host,
and the numeric version does not distinguish builds of the same release.

Filter for `SearchIntegration` and any `InitFunctionProvider` failures:

- `stage=provider-register`: native function-provider registration, client ID,
  activation flags, ownership result, and actual HRESULT.
- `stage=get-function`: whether the host requested the search provider or
  linguistic alternates, whether the function GUID is null/the service CLSID,
  and the actual HRESULT. `function_data1` and `iid_data1` are only the first
  DWORDs of those GUIDs, not complete GUIDs.
- `stage=get-search-candidates`: query presence/length, application-ID presence,
  returned candidate count, and actual HRESULT. No query, application ID, or
  candidate contents are recorded.
- `stage=set-integration-style`: searchbox-style recognition, UI element ID,
  popup visibility, and actual HRESULT.
- `stage=set-result`: feedback presence and actual HRESULT. `E_NOTIMPL` with
  `feedback_applied=false` is the intentional no-search-history policy.

`BeginUIElement(... show_own_ui=true, force_uiless=false)` means the host allowed
the ordinary popup; it does not demonstrate integrated search. Missing entries
from an older DLL without these diagnostics, a capture started after discovery,
or a filtered/lossy capture do not prove that the host never called an API.
If registration succeeds and an unfiltered capture from activation through
typing shows no search-provider request, candidate query, or style negotiation,
the host did not use this API path in that run. `E_NOINTERFACE` for an
unrelated `GetFunction` request is not a search-provider error.
Likewise, a successful candidate query does not prove that a search backend used
the returned alternatives.

`QiQiSearchIntegrationTest` verifies API contracts, mock-manager provider
registration, and real private in-process ETW redaction. Native UILess tests
verify the UI protocol, not TSF-owned TIP discovery or the Windows taskbar
search backend.
Record real-host acceptance separately: before committing, results must actually
reflect conversion candidates rather than only the raw Wubi code. Do not force
commit, hide an unclaimed popup, inject keys, or change ordinary composition
behavior to imitate host adoption.

### Wubi decomposition data

When the external table is first loaded in a host, UI/Verbose capture records
`WubiDecomposition(stage=data-ready, rows=..., bytes=...)`. A missing,
unreadable, or invalid file reports its HRESULT as `WubiDecomposition::LoadBundled`.
Neither record contains the user's input or selected character. A character
with no reviewed split is an ordinary miss, not an error.

### Candidate positioning

Correlate `CandidatePosition`, `CandidatePositionPopup`, and `CandidateVisibility`
by PID/TID, service, activation, and context. Check layout subscription/notification,
request versus callback execution, queried rectangles, DPI, fallback, and final
window position.

`query-result` includes `range=composition-start` when the queried extent comes
from a cloned range collapsed to the start, not from the entire composition.
Clone/collapse failures are separately diagnosed and never reposition the
document selection. Check the first query's raw rectangle against the input
field before relying on any asynchronous confirmation or work-area clamping.

When UI/Verbose capture is enabled, `CandidateGeometry` compares
`before-first-edit`, `after-first-edit`, `post-edit-read`,
`layout-notification-read` and `composition-update-read` stages. It records
the current TSF selection extent, display-surface extent, view/focus window
bounds, window DPI and actual HRESULT/Win32 errors, never selected text or candidate
contents. These diagnostic-only queries do not replace the position source;
each COM boundary rechecks the context and composition before continuing.
For a layout notification, `has_notification_view` and `same_as_notification`
compare the supplied view pointer with the context's current active view.
Different views get separate `notification-*` geometry alongside the active
view's geometry. This is diagnostic pointer equality, not COM identity validation.
Capture the whole cross-display switch without clearing the composition: a
correct move followed by a later incorrect notification must be correlated with
both views and the actual host window, not diagnosed from the first key alone.

`stage=initial-layout-recheck` identifies the one-shot confirmation for a
first-key native popup without a Win32 caret. The preceding
`initial-layout-eligibility` record identifies native-caret and focused-owner
gating without recording input. Correlate the recheck activity with
`stage=layout-request, deferred=true` and the later `layout-callback` /
`query-result`; the request uses strictly asynchronous read access. Verify that
the second rectangle actually changes to the current input position without
another key. A successful request alone, IME show/hide WinEvents, or a later
second-key correction does not prove that the first-key position was fixed.

`stage=initial-key-release-recheck` identifies the separate, one-shot request
after release of the first composition key. It uses the same strict read-only
request and original-composition guards. Compare its subsequent `CandidateGeometry`
and `query-result` with the earlier post-edit confirmation: the SearchHost capture
shows that selection and display extents can already be stale before any text
write. No key value, input or candidate text is included in this stage record.

`visible`, `topmost`, and `has_owner` do not prove that the user can see the window.
`cloaked=-1` denotes a failed DWM query; inspect `cloak_hr`. On first creation,
`CandidateOwner(stage=resolve)` compares the supplied host window and the
selected root by process scope, without logging handles or process identifiers.
`stage=created` compares the requested and actual owner and records whether
creation retried without an owner and the original error. If an AppContainer
cannot create an owned popup using an external root (`ERROR_ACCESS_DENIED`),
`stage=context-retry` records an attempt with the original same-process context
window from that root before the ownerless fallback. A successful retry needs
both a real owner and visible output with `cloaked=0`; Windows may resolve the
supplied window back to its root. Capture from before opening the host to
include these events. `cloaked=2` means the Shell hid the window even if
`CandidateVisibility` reports `visible=true`.
Respect the host's UILess decision. A layout notification returning unchanged
coordinates is not proof that the candidate followed scrolling.

### Shift and input mode

Capture All/Verbose around several left/right Shift taps and a language-bar click.
Correlate `ShiftTap(service=..., attempt=...)`, not isolated toggle messages.
`armed`, `accepted`, and `toggle-complete` describe the normal test-release
sequence. `toggle-confirmed` means an actual release arrived afterward. A
missing `toggle-confirmed` does not mean the tap failed when `toggle-complete`
is present.
`ctrl`, `alt`, `mouse-button`, `other-key-cancelled`, `context-reset-cancelled`,
and `timeout` explain cancellation; the production tap limit is 350 ms.

Hosts may omit test callbacks; actual key-down can arm the same tracker. Hosts
may also omit the actual key-up, so the accepted test key-up completes the
toggle and later actual key-up callbacks only confirm it.
If `OnTestKeyUp` reports `accepted` but there is no `toggle-complete`,
look for `ShiftTapKeyUp` with the same service and attempt. This event records
entry to the actual `OnKeyUp` handler before key filtering, while Shift is still
being tracked. `key=process-key`, `shift_scan=left` or `right`, and
`transition_up=true` can reveal a wrapped Shift release. Other keys and scan
codes are only classified, never recorded as raw values. If the event is
absent for a still-armed attempt, the log does not show which layer omitted
the callback.

If toggling completes but the icon does not change, inspect
`SyncTsfCompartments` HRESULTs and language-bar notifications. API acceptance
does not guarantee a completed system repaint.

### Focus timing

`FocusPerformance(` and `ReloadConfigIfModified(focus_id=` expose integer
nanoseconds. Correlate PID and `id` / `focus_id`; IDs are local to the process.
`reload_ns`, `position_ns`, and `total_ns` measure reload checks, shared status-bar
position synchronization, and total handling. Inspect `config_status`,
`phrase_frequency_status`, `dictionary_reload_calls`, and `completed` separately.

Repeated state does not prove duplicate notifications, and `completed=true`
does not certify every nested operation. These timings include instrumentation;
use the [external benchmark](dev.md#focus-performance-benchmarks) for overhead.

### Composition and activation

Use `TsfLifecycle(`, `TsfCleanup(`, service IDs, cleanup IDs, and activity IDs.
Keep `request_hr` separate from `session_hr`. Queue acceptance, callback exit,
`finished=true`, and local deactivation do not prove that host attributes were
cleared or the composition ended.

`activation-cancel-requested` invalidates an in-flight activation. The outer
activation reports `E_ABORT`; successful late registrations still need teardown.
See the [composition protocol](composition.md#7-log-protocol-and-troubleshooting)
for field meanings, ordering, and reentrancy.

## Test hang diagnostics

`QiQiTsfUiTest` and `QiQiCompositionLifecycleTest` retain phase/function logs
separately from production capture. CTest stores them under
`build\<arch>\tests\ime\test-logs`; direct EXE runs use the current directory's
`test-logs`.

Find the last unmatched `CASE-BEGIN` and inspect phase, assertion, thread, and
modifier-key evidence. A new `CASE-END` resets the watchdog's 60-second inactivity
timer. The child has a 90-second limit; CTest reserves 150 seconds for diagnostics.
Do not override it with `--timeout 90`.

Retain the run's stdout/stderr, dump, archived matching EXE/PDB, debugger commands,
and analysis together. Normal completion produces no dump. The test watchdog is
not a production crash monitor. Probe mode deliberately hangs and fails; it is
not a passing functional test or proof of a historical hang's cause.
Setup and commands are in the [development guide](dev.md#tsf-hang-diagnostics).

## Troubleshooting

- **No events:** check the loaded DLL, actual host PID, registration, subscription,
  capture state, and monitor diagnostics. Session existence alone
  does not prove that events arrived.
- **Access denied:** retain the failing API and actual HRESULT/Win32 code.
  `hr=0x80070005` and `error=5` use different error domains.
- **Success-like statuses:** `S_FALSE` and `TF_S_ASYNC` are not failures and do not
  by themselves certify host writes or cleanup.
- **No layout:** `TS_E_NOLAYOUT` can be temporary; inspect subsequent events.
- **Missing details:** inspect capture loss, buffer eviction, filters, start time,
  and whether the correct DLL/module instance was observed.

Do not log entered text, passwords, clipboard contents, or dictionary phrases.
Exports, ETL, paths, and dumps still require review before sharing.

## References

- [logman create trace](https://learn.microsoft.com/en-us/windows-server/administration/windows-commands/logman-create-trace)
- [TraceLogging capture and display](https://learn.microsoft.com/en-us/windows/win32/tracelogging/tracelogging-record-and-display-tracelogging-events)
- [Windows Performance Analyzer](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/windows-performance-analyzer)
- [Privacy policy](../PRIVACY.md)
