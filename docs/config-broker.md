# QiQiIME configuration broker plan

## Goal

Make a signed `QiQiIMEConfigBroker.exe` the only runtime authority for writing
QiQiIME user configuration and authoritative user-data stores. Normal desktop
clients and AppContainers with the `lpacCom` capability use a cached snapshot
obtained from the broker.
Registration creates two independent local COM classes. The desktop writer
runs as `QiQiIMEConfigBroker.exe`; the Low-integrity reader for `lpacCom` hosts
runs as `QiQiIMEConfigBrokerLow.exe`. Both reuse the same implementation and
read the same store; only the desktop endpoint at writable integrity can
modify it. Neither endpoint has to be permanently running.
AppContainers select their read route from token capabilities before attempting
COM: `registryRead` without `lpacCom` reads the known config/skin registry schema
with `KEY_READ`; a token with neither capability uses validated built-in defaults
and skin catalog with bundled dictionaries. Neither local route writes or probes
the registry/Broker that it lacks permission to use.

This does not turn every configuration field read into a DCOM call. Input,
candidate layout, painting, and status synchronization only access an
in-process immutable snapshot. DCOM is used for initial load, notification
refresh, and explicit save operations.

## Public contract

The broker exposes `IQiQiConfigBroker` and `IQiQiDataBroker`. The configuration
interface has a MIDL-generated native asynchronous facade; the data interface
uses the bounded synchronous `Apply` operation so input code can enqueue work
away from the key/edit path while tools can wait for a structured result. Clients
exchange a bounded binary request/response envelope through a conformant
`byte*` array plus a separate `ULONG` length. MIDL generates an architecture-specific COM
proxy/stub DLL for x86 and x64; the interface itself is not `IDispatch`.
Both classes reuse the same registered proxy for each architecture. The Low
reader uses the existing config IID for synchronous and asynchronous `Read`,
rejects every configuration mutation, and does not expose `IQiQiDataBroker`.
AppContainer mutations still target the desktop endpoint, and failures stay
visible. The split does not bridge or queue writes to a desktop endpoint that
the host cannot activate.
The unpublished v1 ABI is intentionally not retained. The traced v2 ABI uses
new synchronous and asynchronous interface IIDs, so a stale v1 proxy cannot
be mistaken for a compatible implementation.

The binary envelope also checks the exact scalar field count. Adding a field
such as `PhraseCharSelection` requires deploying the Broker and its clients
together; a mismatched field count is rejected with `ERROR_UNKNOWN_REVISION`.

Every operation carries a fixed `QIQI_CONFIG_TRACE_CONTEXT`:

- a process-spanning `trace_id`;
- the client operation's `caller_activity_id`;
- its optional in-process `parent_activity_id`;
- reserved flags, which are currently required to be zero.

The matching `QIQI_CONFIG_TRACE_RESULT` returns the Broker operation
`broker_activity_id`, the last committed trace/activity IDs, the revision at
that commit, and the current snapshot revision. Async calls receive the
context in `Begin_*` and return the result from `Finish_*`.

Configuration operations:

| Operation | Purpose |
| --- | --- |
| `Read` | Return the latest validated configuration, skin catalog, and revision |
| `Save` | Atomically persist a complete configuration for an expected revision |
| `Reset` | Restore safe defaults after an explicit user request |
| `PublishSyncDirectory` | Publish only the validated user-dictionary synchronization directory |

Data operations use one `IQiQiDataBroker::Apply` envelope for:

| Data kind | Mutations |
| --- | --- |
| `UserDictionary` | add, replace, remove, import, rename/forget import source, checked source-entry deletion, merge/replace restore |
| `PhraseFrequency` | reorder, remove, clear, merge/replace restore |
| `PrimaryDictionary` | publish the configured shared snapshot or restore a validated managed custom dictionary |

The data envelope can carry the configuration revision captured by a complete
backup restore. When present, the Broker compares it before the first file write.
It returns the revision after each directory publication in the trace receipt.
The restore client advances to that returned revision for the next data item and
uses it for the final configuration CAS. A stale plan does not replace settings
that another window saved after restore preparation.

Ordinary primary-dictionary publication is pathless: the Broker resolves and
reads the configured custom source, validates/compiles it, and publishes the
managed snapshot. Settings/backup may independently read that source for
preview or export, but normal AppContainer publication does not proxy the
original file contents through the client.

The data request is a checksummed binary envelope with a 32 MiB bound, at most
256 mutations, bounded code/word/count fields, one data kind, and operation-
specific canonical fields. Clients never send a destination path. The Broker
resolves the active user/configured paths from its own validated snapshot and
returns only structured result counts plus the phrase ChangeSync version or the
managed restored-primary path when applicable.

Source-entry deletion sends only the stable source ID and a SHA-256 preview
revision, not a destination path or a caller-selected deletion list. Under the
dictionary writer lock, the Broker recomputes the plan from its current source
metadata, protected entries and canonical dictionary path. A changed preview
returns `ERROR_REVISION_MISMATCH` without applying that deletion. Only exclusive,
unprotected user entries and the selected source record are removed; the
existing atomic-write and interrupted-publication recovery rules still apply.
Older Brokers reject the new operation, so update runtime and tools together.

The wire envelope carries:

- format magic and schema version;
- request/response operation;
- monotonically increasing 64-bit revision;
- expected revision for writes;
- bounded UTF-16 strings;
- complete scalar `QiQiConfig`;
- active skin catalog;
- checksum.

Malformed, unsupported, oversized, or truncated data is rejected with a real
HRESULT. Save uses optimistic concurrency: if the expected revision is stale,
the broker returns `ERROR_REVISION_MISMATCH` without writing anything.
The fixed-order scalar projection includes Space/Enter and single-character
modes. Clients with a different scalar field count are rejected with
`ERROR_UNKNOWN_REVISION`. Update the Broker, tools, and both IME architectures
together; reopen hosts still running an older IME DLL after the upgrade.

## Ownership

### Broker-only state

Only the broker is allowed to write:

- `HKCU\Software\QiQiIME`;
- the skin catalog under `Software\QiQiIME\Skins`;
- `UserDictSyncDirectory`;
- the configuration sequence.
- `ConfigCommitTraceId`, `ConfigCommitActivityId`, and
  `ConfigCommitRevision`.

The Broker also serializes all authoritative writes to the configured user
dictionary, phrase-frequency file, and managed restored custom-primary file.
Desktop tools do not retain a second production write path for these stores.

The exceptions are intentionally user-directed:

- an export or ZIP backup file is written to the destination explicitly
  selected by the user;
- Dictionary Manager reads an explicitly selected import file locally, then
  sends parsed semantic entries and source metadata to the Broker;
- Settings reads a selected backup locally, then restores semantic user data
  through the Broker;
- diagnostic files remain owned by `QiQiIMEDiag` and Log Monitor, not Settings;
- derived `.qdict` caches may be written locally where a full-trust process has
  permission, but are not authoritative user data.

An AppContainer with `registryRead` but not `lpacCom` reads the root and known
skin keys through package-specific `KEY_READ` ACEs. Production code selects that
route from token capabilities before DCOM; it does not enumerate arbitrary
descendants or expose arbitrary registry paths. A token with neither capability
uses the in-memory built-in snapshot and does not access this registry state.

Installer uninstall/cleanup remains an administrative exception because it
removes user data only after explicit user confirmation.

### Client state

Each process keeps the last valid decoded `ConfigSnapshot` in a synchronized
cache. Consumers copy values from that cache:

- key handling;
- candidate rendering;
- status bars;
- theme and font resolution;
- dictionary loading;
- settings previews and dialogs.

The cache is invalidated only by the global configuration compartment or a
successful local save. An unchanged reply is checked against the revision in
its request, not the current cache. If a newer snapshot already arrived, the
client uses it without copying older trace fields onto it.

## IPC and notification flow

Read:

1. Before the first transport call, the client checks the process token:
   desktop selects the normal Broker; `lpacCom` config reads select the separate
   Low reader. Otherwise `registryRead` selects the read-only registry; no
   capability selects built-in defaults.
2. A Broker read decodes one complete snapshot. A registry read validates the same
   complete schema locally. The built-in route creates a default `QiQiConfig`,
   built-in skin catalog, empty sync-directory address, and revision zero. The
   Broker checks the committed revision before and after reading the store and
   retries if the other process committed during that read.
3. The selected snapshot is copied into the same local cache.
4. A registry-only AppContainer never activates the Broker, and the no-capability
   route never opens the configuration registry.
5. Hot paths read only the cache; registry and DCOM are not queried per focus or
   keystroke.

Save:

1. The client sends the expected revision and complete validated snapshot.
2. The broker validates and saves it in a KTM registry transaction.
3. The broker publishes dictionary/channel addresses if needed.
4. The broker increments the durable configuration sequence and atomically
   records `ConfigCommitTraceId`, `ConfigCommitActivityId`, and
   `ConfigCommitRevision` in the same transaction.
5. A stale CAS does not update the sequence or commit trace metadata.
6. The broker increments the global TSF `VT_I4` compartment after commit.
7. A TSF notification failure is reported in the snapshot but does not roll
   back the durable configuration or its trace metadata.
8. Other processes receive the event and refresh once.
9. A client updates its own cache only after the broker returns the committed
   revision.

An unchanged synchronization-directory publication keeps the same revision
and does not emit another TSF notification.

`VT_I4` is notification only. The revision token may wrap; readers compare the
full broker revision and tolerate notification-token rollover.

Desktop startup is not coupled to Broker activation. If the process cache is
empty and a Broker read fails, ordinary desktop tools load the durable
registry snapshot, including its revision, for immediate display. Settings then
requests an asynchronous Broker refresh and preserves any draft that the user
has already changed while the refresh is in flight. A save still uses the
Broker and expected-revision CAS; the registry fallback is a startup snapshot,
not an authority for writes. Normal IME input follows the same registry-first
fallback and does not wait for either Broker or Launcher.

DCOM connection points and callback sinks were considered. They add a reverse
activation path from the broker into UWP/LPAC clients and are therefore more
dependent on package COM ACLs, marshaling availability, and client liveness.
The TSF global compartment is already available to ordinary UWP and full-trust
hosts, so it remains the non-authoritative wake-up signal. The complete revision
and content are always read from the broker after that signal.

The public client API is asynchronous for notification-driven refreshes.
After a compartment event, one process worker creates an `AsyncIQiQiConfigBroker`
call through `ICallFactory`, waits with `ISynchronize`, and finishes the native
asynchronous call. It then publishes the decoded result to the synchronized
cache or registered UI thread's message-only window. This keeps TSF and input
threads away from DCOM. Explicit UI saves may use the synchronous interface.
Clients already initialized as STA reuse that apartment; the client helper owns
and uninitializes COM only when it initialized the thread itself.

## Performance rules

The following paths must make zero DCOM calls:

- `OnKeyDown`, `OnKeyUp`, and candidate selection;
- composition creation, candidate layout, and painting;
- focus enter/leave;
- each timer tick;
- reading individual UI fields.

Broker calls are limited to:

- first access in a process;
- one refresh after a committed configuration notification;
- explicit Save, Reset, or backup restore;
- opening a Settings/Dictionary Manager view whose cache is not current.

Phrase learning and input-time pin/delete/block update the in-memory
`DictionaryState` immediately, then enqueue one deferred persistence request.
The worker uses the Windows module-aware system thread pool, serializes queue
consumption, and combines phrase changes into one ChangeSync publication.
A retryable failure remains queued for only that target; other dictionary or
phrase destinations continue in the same run. The worker never treats a write
receipt as proof that local state has consumed the peer journal. The explicit
clipboard add-word action uses the same worker and returns its confirmation
after the authoritative write.
TSF teardown schedules a drain without waiting for the Broker. A user-dictionary
request carries its configured selection, including an explicit empty value
for the default. The writer checks it under the same lock as the mutation.
Unbound or stale requests fail before any file write; a stale asynchronous
edit is reported and is not replayed. Tool mutations are synchronous because
their UI is already reporting completion. Input
Metrics continue to measure KeyCallback, EditSession, CandidateQuery/Update,
Commit, and Cleanup; no candidate text, code, or path is added to Metrics.
Data calls retain the originating trace activity and use the existing
`DataClient`/`DataBroker` operation spans.

Event bursts are coalesced, with a pending refresh retained if a newer event
arrives while the current read is in flight. A failed refresh retains the last valid snapshot
and is retried with a bounded delay. Input is never blocked waiting for a
broker retry. A queued request holds a DLL reference until the worker returns,
including destruction of any callback captures.

## DCOM security

- Local activation only; remote activation rights are not granted.
- Broker process is the signed installed executable and runs as the
  interactive non-AppContainer user, never as SYSTEM.
- Broker registration writes valid self-relative Access and Launch security
  descriptors with owner/group and protected DACLs.
- At COM startup, both automatically activated and replacement Brokers pass
  the AppID GUID explicitly to `CoInitializeSecurity` with `EOAC_APPID`.
  COM reads `AccessPermission` and `AuthenticationLevel` for this AppID
  without relying on an executable-name mapping. Launch and activation checks
  remain under the registered `LaunchPermission`.
- The custom AccessPermission grants local execute rights (`0x03`) and the
  LaunchPermission grants local execute/activation rights (`0x0B`) to:
  - the interactive user session;
  - SYSTEM and Administrators;
  - `S-1-15-2-1`;
  - `S-1-15-2-2` where applicable;
  - the `lpacCom` capability SID; and
  - package SIDs derived from Windows `SearchHost.exe` / `SearchApp.exe`
    package folders discovered under `%WINDIR%\SystemApps`.
- Windows SearchHost carries `registryRead` but not `lpacCom`. Its DCOM
  activation would fail before Broker method dispatch even with package-specific
  ACEs. Package DACLs are not a substitute for a missing capability. The client
  therefore selects the narrow read-only registry route before attempting DCOM;
  this is not an activation failure followed by fallback. The interface-language
  shortcut in read-only hosts is disabled and directs users to change settings
  in another app or in QiQi Settings.
  Switching Chinese/English input mode is a separate action and needs no write.
- Clients use packet privacy and identity impersonation.
- The broker verifies that the caller token belongs to its user SID. Desktop
  callers must use the broker's session; same-user AppContainer callers may
  cross the reported COM impersonation session for reads and mutations.
  The broker must successfully leave the caller's impersonation context
  before reading or mutating the store. A failed revert fails the request.
- The dedicated reader uses its own CLSID, AppID and session objects. Startup
  refuses to register this class unless the process has Low integrity. Desktop
  handoff or shutdown does not stop this reader; the installer stops both with
  `--shutdown-all`. `--shutdown --reader` stops only the reader for diagnostics.
- The desktop endpoint can still be first activated at Low integrity by other
  callers. In that case reads remain available to authorized clients, and
  mutations return the internal
  `ERROR_RETRY` handoff result instead of attempting a write with insufficient
  integrity. A desktop client also treats `REGDB_E_CLASSNOTREG` as an
  activation-time handoff trigger because a Low server's class object may be
  unavailable across the integrity boundary. The client serializes handoff,
  releases the existing proxy, stops the Low server, starts the Broker
  executable next to the calling module, waits for its Ready/Writable events,
  and retries once. The replacement Broker is created suspended using the
  caller's desktop identity. Before its first user-mode instruction, the
  child token is lowered to Medium integrity and unnecessary privileges are
  disabled. Administrators is not rewritten because Windows may mark that
  group mandatory in an elevated token, and
  `SeChangeNotifyPrivilege` is retained when available. Its absence is reported
  as `ERROR_NOT_ALL_ASSIGNED` and is nonfatal. The launch token is queried to
  verify RID 8192, then the primary thread is resumed.
  The handoff releases its session mutex on every exit path. Startup waits
  for Writable within a fixed budget even if a duplicate child exits first.
  This path does not depend on linked-token APIs or
  `SeAssignPrimaryToken`. AppContainer clients do not perform this process
  handoff.
- No method accepts arbitrary registry paths, arbitrary file paths, COM
  commands, or ACL changes.
- A process not carrying one of the allowed principals receives
  `E_ACCESSDENIED`.
- Registry read ACL repair runs after config/skin transactions complete for the
  schema-known root/catalog/skin/palette keys. It grants `KEY_READ` only.

The broker cannot prove that a call originated in `qiqiime.dll` rather than a
different component of the host process. The security boundary is therefore
the calling user/package/security principal, not an individual in-process DLL.
The API's limited field-level behavior is part of the trust boundary.

The Windows search package family is intentionally discovered at registration
time. A package SID must not be treated as a stable cross-Windows-build
constant.

## Lifetime and registration

The two Broker executables and the Launcher use the Windows GUI subsystem to
start without opening a console. In PowerShell, pipe `--help` to `Out-Host`
so the shell waits for the output before displaying the next prompt:

```powershell
.\QiQiIMEConfigBroker.exe --help | Out-Host
.\QiQiIMEConfigBrokerLow.exe --help | Out-Host
.\QiQiIMEBrokerLauncher.exe --help | Out-Host
```

Help prints the build version and architecture on the first line and exits
without waiting for input.

- Each executable has a dedicated CLSID/AppID. The writer has a cyan hub
  icon, and the Low reader has an amber lock icon. Use the
  [icon generator](../scripts/generate_monitor_icon.ps1) with `-BrokerOnly` or
  `-BrokerLowOnly` to regenerate the respective icon.
- `QiQiIMEBrokerLauncher.exe` is an unelevated desktop wake listener built in
  [src/launcher](../src/launcher). It has no COM class or relay API. It reads
  the saved preference and manages the current user's scheduled-task entry,
  but does not link the Broker server or open either authoritative store for
  writing.
  Its green lightning icon is generated with
  `-BrokerLauncherOnly`. Omit arguments to listen; use `--shutdown` to stop only
  the listener (an enabled task may start it again), `--help` for the version
  and commands, or `--version` for the version alone. The per-session wake event
  carries no payload and only requests startup of the existing writer; it does
  not authorize an operation.
  MSI installs one native Launcher, but no machine-wide startup entry.
  **Save settings and dictionaries in restricted apps** is an opt-in in the
  desktop Input tab, off by default. The desktop Broker creates or updates
  `QiQiIMEBrokerLauncher-<user SID>` in the current user's Task Scheduler
  root. The task uses the interactive, non-elevated token (`LUA`). It starts at
  logon and has a time trigger that repeats every minute without expiring.
  If the task is already running, it skips the trigger; otherwise it starts the
  Launcher regardless of the previous exit code. Battery power does not
  suppress it, and it has no execution time limit. Failed task registration
  logs the operation, failing configuration stage and original HRESULT, not
  the task name, user SID or executable path. The Broker updates or
  disables the task before committing the preference; a registry commit
  failure restores the previous task state. After a successful commit, the
  Broker requests an immediate run of the same task or stops the current
  session's listener. MSI maintenance uses `--suspend-logon` to disable the task
  and stop the listener before files are replaced or removed. Starting a
  missing task reports the lookup error; disabling or removing a missing task
  is a no-op. Suspending still stops the listener when the task is missing.
  If the task exists, suspension disables it before stopping the listener and
  checks for remaining Scheduler instances when their stop is incomplete.
  Upgrade or rollback reapplies the saved preference; explicit uninstall
  deletes the task.
  The old `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`
  `QiQiIMEBrokerLauncher` value is removed during every migration; it is no
  longer created. A disabled preference also makes a manually started
  listener exit normally without listening.
  The Launcher waits for relay-specific readiness from an unelevated Medium
  writer; a generic writable desktop Broker is not sufficient.
  `QiQiConfigBrokerWritePullTest` exercises an atomic quick-settings batch,
  a phrase-learning operation, and single user dictionary edits through
  `Submit` in a Low process,
  using an OS-created `lpacCom` token and a local COM security fixture.
  It uses the real, unelevated desktop writer and checks both the delivered
  commit status and the re-read private stores. It also checks the request
  size boundary and verifies that the Low endpoint rejects unknown operations
  with a correlated receipt before it tries to wake the writer. If the wake
  event is temporarily absent during sign-in, the Low submitter waits at most
  10 seconds for that event. Once the event is available it wakes the writer
  exactly once; it never replays the operation after pipe connection or receipt
  uncertainty. A Launcher still absent after the grace period produces the
  original transport failure with no receipt. These tests
  do not exercise packaged UWP activation or DCOM marshaling. The separate
  [packaged write-relay acceptance](../tests/hosts/uwp/README.md#packaged-write-relay-acceptance)
  reuses the same v3 request and receipt codec on the desktop side.
  The writer initiates the local named-pipe connection. Both sides check the
  peer's session, user SID, integrity, elevation and executable path before
  transferring a typed request. The writer acknowledges success only after
  the relevant store commits.

  [cfgnotify](../src/broker/cfgnotify.h) owns the local wake/pull transport;
  [cfgproto](../src/common/config/cfgproto.h) is the wire codec shared by the
  client and both Broker endpoints.
  Wire version 3 replaces the unpublished single-field payload.
  It uses one little-endian message per request or receipt with a 32-byte common header:
  magic, version, operation code, payload byte count, and request GUID.
  The message is bounded to 64 KiB; the decoder checks the actual received size
  before dispatch. Request payloads begin with the existing trace context.
  Receipts echo the operation code and request GUID and start with a commit
  HRESULT; a failure has no operation-specific result.
  Installed and isolated requests/receipts have different magic values. Both
  the Low relay and the writer check the domain, so the packaged fixture's
  staged requests cannot change the installed store even though it uses the
  same COM class ID.

  | Operation | Request after trace context | Result after successful commit HRESULT |
  | --- | --- | --- |
  | 1: Quick settings | Expected configuration revision (`u64`), field count (`u32`), then `(field ID, value)` pairs (two `u32` values per pair) | Committed configuration revision, notification HRESULT |
  | 2: Phrase learning | Existing data request encoding, limited to one phrase-frequency reorder | Phrase-frequency baseline GUID and sequence |
  | 3: User dictionary edit | Existing data request encoding, limited to one pin, unpin, delete, or block | None; the commit HRESULT is sufficient |

  Quick settings accept distinct fields from this allowlist: candidate page
  size (ID 1), show status bar (ID 2), built-in primary dictionary (ID 3:
  Jidian or Haifeng), Jidian extra dictionary (ID 4), and UI language (ID 5:
  Chinese or English). The two boolean fields use `0` or `1`. The client
  uses the revision already applied to its menu, and sends the write off the
  UI thread. The writer validates the batch and revision before one save.
  Duplicate fields, invalid values, and stale revisions leave all settings
  unchanged. A success receipt must advance the revision by exactly one;
  a malformed or exhausted registry revision is rejected before commit.
  The app refreshes its snapshot separately after completion.

  User dictionary edits allow only Add of `^word` (pin) or `!word` (block),
  and Remove of `^word` (unpin) or `word` (delete). Unpin keeps the entry as
  an ordinary user word. The relay rejects batches, other mutation kinds,
  and operands that cannot round-trip as one dictionary token.

  New operations get new codes and use the same framing. Unsupported versions
  and malformed lengths fail before dispatch; an unknown operation or a
  disallowed data mutation gets an explicit rejection receipt. No operation
  accepts a destination path or a whole dictionary. A request GUID correlates
  receipts, not retries: a missing receipt leaves the outcome unknown, so
  inspect the relevant store before resubmitting. The dictionary worker
  reports the failure, drops that request without replay, and continues
  with the remaining queued edits.
  Only a Low Reader bound to the installed store or a GUID-suffixed pull test
  store can expose `IQiQiWriteRelay`. It does not expose `IQiQiDataBroker`. The
  server verifies the impersonated caller's real user, session, AppContainer
  state, and enabled `lpacCom`, then reverts before parsing or relaying. The
  desktop endpoint does not expose this interface. Registration maps its IID
  to the existing architecture-specific proxy.
  The Low relay checks the opt-in before waking the writer. Medium repeats
  the check under its mutation lock against the current configuration, so a
  queued request cannot write after opt-out has committed. This does not gate
  desktop configuration or dictionary writes.
  Only a valid opt-in value enables persistence; a malformed value cannot
  appear enabled in the settings snapshot or in a subsequent backup.

  `Submit` returns a transport/admission HRESULT. On receipt delivery its
  return value is `S_OK`; clients must also check the commit HRESULT in the
  request-correlated receipt. Invalid frame headers are rejected without a
  receipt. Unsupported operations and rejected fields with a valid header use
  the existing v3 error receipt. Admitted relay calls use paired `relay-write`
  trace events; the closing event reports the actual commit HRESULT, even when
  `Submit` successfully delivered a rejection receipt. Admission and framing
  failures are logged without any request payload or caller identifiers.
  The test uses separate phrase and user dictionary files under
  `broker-pull-fixtures\<fixture GUID>`, regardless of the configured user
  dictionary path. The installed client keeps restricted writes as single
  requests and does not queue failed relay operations for automatic replay.
- `-Embedding` runs that executable's class factory. `--register` and
  `--unregister` on the desktop executable manage both classes.
- The broker uses its own `QiQiIME.ConfigBroker.TraceLogging` provider GUID
  `{8E7B9D31-5A42-4C81-9F11-202610290011}`; it does not initialize or reuse
  the in-process `QiQiIME.TraceLogging` provider.
- Broker diagnostics cover command parsing, registration/unregistration,
  singleton acquisition, COM security/class registration, idle or requested
  shutdown, class-object revocation, and the final HRESULT. Diagnostics never
  include raw command lines, registry keys, or user configuration values.
- If TraceLogging registration fails, the Broker keeps logging to
  `OutputDebugString` and, when explicitly enabled, its diagnostic file instead
  of silently dropping startup failures.
- Configuration RPC Start/Stop events use ETW `ActivityId`,
  `RelatedActivityId`, and a structured `trace_id` field. A Broker operation
  activity is related to the client operation activity, and client cache
  refresh events can relate to the durable commit activity even when the
  subscriber runs in another process.
- Log Monitor decodes `trace_id`, groups the display by trace activity
  ancestry, supports trace/activity filtering, and includes all three IDs in
  copied and exported logs.
- MIDL generates one registered proxy/stub DLL per architecture from the
  `IQiQiConfigBroker` definition. Clients never query `IDispatch`.
- `QiQiIMEConfigProxy.dll` is not a second server. It is an in-process
  architecture-specific marshalling library loaded by the calling process;
  only `QiQiIMEConfigBroker.exe` can write the authoritative configuration.
- The broker uses per-user identity and idles out after a bounded inactivity
  interval once no objects or server locks remain.
- A named singleton prevents duplicate processes for each endpoint in a
  session. MSI maintenance stops the installed Launcher before stopping both
  endpoints and waits for their shutdown before proceeding. Its commit action
  refreshes the current user's task and immediately restarts the listener when
  the account has opted in.
- Runtime readiness, writability, handoff, stop, and singleton state use
  per-session named events/mutexes. Test-only registry subkeys hash into the
  same names so isolated Low-to-Medium regressions cannot signal the production
  instance.
- Installation registers both native executable paths and replaces their AppID
  DACLs. Both classes use the existing proxy for each client architecture.
- Uninstall removes both registrations and executables, and deletes the
  initiating interactive user's Launcher task. Windows Installer does not
  edit other users' offline profiles. If they opted in, their task points to
  the removed executable after uninstallation, so no listener can start. The
  ZIP unregister script also deletes the initiating user's task and stops
  their listener after machine unregistration succeeds, without clearing the
  saved preference or dictionaries by default.

## Implementation phases

### Phase 1: codec and storage

1. Move QiQi registry store operations into a broker-only static library.
2. Add a versioned wire codec with malformed-input and limit tests.
3. Add a broker request handler that performs read/save/reset under a single
   synchronization boundary.
4. Preserve existing registry transaction, ACL, skin-catalog, and error
   behavior.

### Phase 2: broker process and security

1. Add the executable, custom-interface class factory, idle lifetime, and
   registration commands.
2. Add COM security ACL tests and caller identity/session checks.
3. Extend the UWP, Full Trust, and LPAC fixtures to activate the broker and run
   read/save/no-write-back regressions.

### Phase 3: client cache and reads

1. Add the DCOM client and process-wide immutable snapshot cache.
2. Route `LoadConfig`, skin lookup, and config revision queries through the
   broker.
3. Remove broker RPCs from focus paths.
4. Keep defaults and last valid cache on broker failure.

### Phase 4: all writers

1. Route Settings OK, Quick Settings, dictionary selection, backup restore,
   skin initialization/publishing, and sync-directory publication through the
   broker.
2. Return conflicts and save failures without touching package-private HKCU.
3. Make the broker publish the global compartment after commit.

### Phase 5: integration and packaging

1. Update installer registration and staged files.
2. Add x64/x86 client tests and x64/x86 server activation tests.
3. Run Common, Settings, DictManager, Service, UWP, Full Trust, and LPAC
   regressions.
4. Verify source scans find QiQi user-registry access only in broker/store and
   approved uninstall cleanup.
5. Build MSI only if explicitly requested.

## Test matrix

Implemented local tests cover:

- every `QiQiConfig` scalar round-trip;
- enum/range/string-limit rejection;
- malformed binary, unknown version, trailing bytes, checksum failure;
- revision rollover and stale save;
- repeated identical saves;
- transaction failure and short write;
- skin catalog integrity;
- registry shadow independence.

Implemented process tests cover:

- Broker registration, direct-launch rejection, duplicate-instance shutdown,
  and idle/restart behavior;
- synchronous and native asynchronous DCOM;
- process-control Low-to-Medium handoff without COM registration, including a
  missing-server restart and the already-writable fast path;
- signal-only cold startup from an actual Low token, without restarting the
  Reader, when the test launcher is run from an unelevated desktop session;
- current-user Task Scheduler registration, user SID/LUA binding, logon and
  one-minute recovery triggers, single-instance policy, disable/re-enable/delete
  lifecycle, registry-save rollback, and legacy `Run` migration;
- STA synchronous client use;
- concurrent writers and stale expected revisions;
- x86 callers through the architecture-specific proxy to both x64 endpoints:
  desktop first and Low Reader first. A Low x86 client against the running Reader
  must return the exact revision committed through the desktop endpoint without
  restarting either process. The Reader-first arm also reads while the desktop
  endpoint is stopped;
- sync and native-async operation trace propagation, CAS preservation, and
  restart-persistent commit trace metadata;
- Broker diagnostic Start/Stop pairing without configuration payload leakage;
- Log Monitor trace-ID filtering, correlation display, and export;
- proxy static-runtime loading;
- Settings, Dictionary Manager, Log Monitor, and TSF regressions.

When these DCOM process tests run without elevation, they register the Broker
and architecture-specific proxies under `HKCU`. Elevated processes use a
temporary `HKLM` registration because Windows does not reliably merge the
per-user proxy entries into an elevated WOW64 `HKCR` view. The registration assertions open the target build's 32-bit or 64-bit view
explicitly rather than using the PowerShell host's view.
`QiQiConfigBrokerDcomTest` and `QiQiConfigBrokerCrossArchTest` return CTest skip
code 77 when a machine or per-user registration already owns the fixed CLSID.
They use a private store and stop only processes using that store. The cross-
architecture test starts the servers deliberately; it does not exercise
automatic AppContainer activation. See the [installed-host matrix](../tests/hosts/uwp/README.md#installed-broker-startup-order) for that check.

Remaining real-host acceptance tests:

- broker outage before and after commit;
- ordinary UWP read/write;
- packaged Full Trust read/write;
- LPAC `zero` denial and `lpacCom` success;
- wrong user/session denial;
- duplicate/lost/late notification under a real host.

The performance acceptance check records broker call sites and asserts that
key handling, focus handling, candidate layout, and candidate painting issue
zero broker calls.
