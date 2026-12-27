# UWP and AppContainer Compatibility

## Scope

QiQiIME is an in-process TSF COM component. Its DLL runs with the host's token
and cannot bypass file, registry, mapping, or notification access restrictions.
Microsoft Store origin, MSIX packaging, an application name, or low integrity
alone does not establish AppContainer identity; inspect the actual hosting token.

TSF immersive/COM-less category registration and successful synchronization tests
do not certify every UWP, browser sandbox, packaged desktop app, or game.

The taskbar indicator uses a host-specific menu contract. SearchHost and the
dedicated UWP host advertise QiQiIME as an AppContainer TSF menu item but still
deliver clicks through `ITfLangBarItemButton::OnClick`; they do not call
`InitMenu`. QiQi therefore handles left-click mode toggling and opens right-click
quick settings with `TrackPopupMenuEx` on the original TSF thread. The focused
TSF context window is preferred as the menu owner, with an internal owner
window fallback. This does not depend on a host pumping posted messages after
the click callback. `InitMenu` remains available for hosts that implement the
standard TSF menu contract. Desktop hosts retain the original custom-menu path.

Searchbox candidate integration exposes the complete candidate model through
`ITfCandidateListUIElement`, including every candidate string and the real page
starts/current page. The host renders and navigates that model; QiQi keeps global
selection indices and raw strings in this integration mode. Ordinary desktop and
UILess presentation use the same candidate/page state with display annotations.

## Deployment and permissions

Normal [ZIP/source registration](../scripts/register_ime.ps1) grants the resolved
DLL directories and shared `data` directory read/execute access with inheritable
file/subdirectory permissions for:

| SID | Group |
| --- | --- |
| `S-1-15-2-1` | ALL APPLICATION PACKAGES |
| `S-1-15-2-2` | ALL RESTRICTED APPLICATION PACKAGES |

These are broad application-package groups, not per-application IDs.
The script does not grant write access. `-VerifyOnly` and
`-EnableCurrentUserOnly` skip that ACL step. MSI installation also attempts
package-group read/execute access on the installation directory.
Check actual ACL results; location under Program Files does not prove access.

Runtime configuration is no longer read from the host package's virtualized
`HKCU` view. `QiQiIMEConfigBroker.exe` owns all configuration writes and the
real desktop-user skin catalog. Desktop hosts use the normal Broker.
AppContainer and LPAC hosts with `lpacCom` obtain a validated configuration
snapshot from `QiQiIMEConfigBrokerLow.exe` (amber lock icon) through local DCOM.
Its class and lifecycle are independent of the desktop writer's, so saving in
Settings does not stop it. The same Low endpoint relays only allowlisted quick
settings and single dictionary edits from `lpacCom` callers; it does not open
the authoritative stores for writing. Saving is off by default. In desktop
Settings, select **Input → Save settings and dictionaries in restricted apps**
and apply to enable it for the current user. The native launcher runs in that
user's unelevated session and on later sign-ins. Turning the option off removes
its sign-in entry and rejects new writes, including requests queued before the
writer receives them. Reads and already saved data are unchanged. There is no
elevation or read-only fallback for a failed write.
Broker registration grants the package groups and `lpacCom` capability local
DCOM access rights.

Taskbar Search requires one narrow exception. Its SearchHost LPAC token carries
`registryRead` but does not carry `lpacCom`, so its `CoCreateInstance` is denied
before Broker method dispatch even when package-specific DCOM ACEs exist. QiQi
detects `TokenCapabilities` before transport and therefore does not call
`CoCreateInstance` for this route.
Windows Search package identities are discovered from
`%WINDIR%\SystemApps`, and their package and package-capability SIDs receive
only `KEY_READ` on the config root plus the known skin schema:
`Skins`, `Catalogs`, the active catalog, built-in skin IDs, and `Light`/`Dark`.
SearchHost uses that direct read whenever its read-only route lacks a cache.
It decodes the same complete configuration, skin catalog,
sync-directory address, and commit metadata, then commits the validated result
to the normal cache. It never writes registry values or walks arbitrary
subtrees. A successful startup or refresh requires no further registry read on
subsequent focus/input operations.

An AppContainer with neither `lpacCom` nor `registryRead` uses a third route:
default `QiQiConfig`, the versioned built-in skin catalog, no sync-directory
address, and no user-registry snapshot. It does not attempt DCOM or open the
configuration registry. The engine still uses readable bundled dictionaries
and falls back to its compiled core dictionary if the package file ACLs do not
expose the bundled data. This route is intentionally read-only and does not
reflect desktop preference changes.

Search package and package-capability SIDs are also added to local-only AppID
DCOM ACLs for package hosts that do carry `lpacCom`. Access and Launch use
valid local-only DACLs: `0x03` for access and `0x0B` for launch/activation. The
Broker still rejects callers whose token does not match its user SID and
Windows session. Adding DCOM ACEs cannot grant a capability that is absent from
the caller token.

For an uncommon package identity that is not automatically discovered, use
[repair_appcontainer_access.ps1](../scripts/repair_appcontainer_access.ps1):

```powershell
# Inspect installed package identities.
.\scripts\repair_appcontainer_access.ps1 -Action List

# Read-only diagnosis for one package.
.\scripts\repair_appcontainer_access.ps1 `
  -Action Diagnose `
  -Reader `
  -PackageFamilyName Contoso.App_1234567890abc

# Preview the exact package-only ACL changes.
.\scripts\repair_appcontainer_access.ps1 `
  -Action Grant `
  -Reader `
  -PackageFamilyName Contoso.App_1234567890abc `
  -WhatIf

# For a nonstandard development path whose parent folders also deny traverse,
# explicitly include ancestor Traverse ACEs.
.\scripts\repair_appcontainer_access.ps1 `
  -Action Grant `
  -Reader `
  -PackageFamilyName Contoso.App_1234567890abc `
  -IncludeAncestors
```

Run `Grant` or `Revoke` from an elevated PowerShell. The tool modifies only the
selected package SID: DCOM local access/activation and ReadAndExecute on the
registered Broker/proxy paths. It does not grant Everyone, FullControl, or a
new package capability. The package must already carry the capability needed
for COM/LPAC use. `-Reader` selects the Low AppID for `lpacCom` configuration
reads. Omit it to diagnose or repair the desktop AppID or an older installation.

An MSI reinstall or upgrade re-registers the Broker and replaces its AppID
DCOM ACLs. Re-run `Diagnose` after installation; if the manual entries are gone
and the package still needs them, preview and reapply the package-only grant.
Do not change machine-wide DCOM restrictions.

On the tested machine, restarting only the Broker after a package grant did
not restore activation; signing out of Windows and back in did. A later
activation was denied again with the grants still present, so a successful
probe immediately after sign-in is not enough to verify ongoing access.

If the test host reports `create=0x80070005`, correlate the failure with a
DistributedCOM event for this Broker before investigating dictionary files.
`Diagnose` reports explicit package ACEs, not the effective permissions from
all groups. In the UWP **Probe Config Access**, `create` and `read` must both
succeed after publication, and `revision` should match the published
configuration revision. `blanket=0x80004001` is expected because the UWP probe
skips `CoSetProxyBlanket`. For a reload failure, start Verbose IME capture
before saving the dictionary setting and keep capturing through publication,
the probe, and the next composition in the same running host.
If activation fails again while the package grants are still present, keep the
ACLs unchanged and include Broker startup and any Low-to-Medium handoff in the
trace. Compare the probes before and after the instance changes.
On Windows 11 build `26300.10188`, the same `com` host and package grants
permitted a read from the Low Broker but not activation of an unelevated
Medium Broker. This reproduced both after a desktop write handoff and when
DCOM itself started the Medium Broker for Settings. Changing the handoff
launcher alone does not address this case.
The [standalone activation fixture](../tests/hosts/uwp/README.md#standalone-lowmedium-com-activation-test)
also reproduced the denial with its own package, CLSID, AppID and a synthetic
`IStream` response. The desktop probe read the same unelevated Medium process
that the packaged probe could not activate. This verifies the result for the
tested build and registration, not a general rule for all UWP COM servers.

With both new endpoints installed, verify the same running `com` host can read
a new configuration revision and use a newly published dictionary after a
desktop save without restarting the Low reader. Then stop only the reader
(`--shutdown --reader`) while the desktop writer remains running and verify a
fresh Low reader starts and reads the same revision. In Task Manager, record
the PIDs of `QiQiIMEConfigBrokerLow.exe` and `QiQiIMEConfigBroker.exe`
separately. These checks require the updated IME, Broker registration, and UWP
probe.

Registry access for desktop maintenance remains separate from runtime access.
Synchronization data grants read/traverse access, not write access. Other
qualifying applications may therefore read shared dictionary phrases but do
not gain direct write access to the Broker's registry. DACL repair runs only
after registry/catalog transactions complete; child keys are not traversed or
modified during KTM transactions. Do not open the entire user profile to solve
an access problem.
See the [privacy policy](../PRIVACY.md) for the disclosure boundary.

## Dictionaries and synchronization

Desktop defaults place user files under `%LOCALAPPDATA%\QiQiIME`, but a container's
environment, redirection, and effective token can change its paths and access.
Do not derive the desktop user's sharing directory from the container's own
`LOCALAPPDATA`.
The desktop runtime resolves the current user's Known Folder rather than trusting
an arbitrary `LOCALAPPDATA` override. If it cannot resolve that folder, it fails
without falling back to the temporary directory or the current working directory.

Import-source metadata is stored beside the desktop user dictionary as
`user_dict.qsrc`. It is management metadata, not an input dictionary, and is
not copied to AppContainer/LPAC `LocalLow` or the shared synchronization
directory. The channel exposes only effective dictionary state in `snapshot.txt`
and incremental changes. Source names, original filenames, hashes, timestamps
and ownership links remain with the full-trust Dictionary Manager. A low-integrity
input host is not a second metadata writer or authority.

Both sharing channels grant full control to the publishing user's SID, not
the file's current owner: elevated and ordinary processes can have different
default file owners. AppContainer/LPAC access remains read/traverse only.
Channel creation repairs an existing journal's DACL under the writer lock
before reading it, preserves its version/content, and reports the failing step
and actual error if repair or reading is denied; it does not delete unreadable data.

A replacement system primary dictionary uses the same managed publication
infrastructure but a separate read-only channel:
`primary_dict.qdict.sync\snapshot.qdict`. Desktop Settings, Dictionary Manager
or the active desktop IME may validate/read the selected source for their own
UI or backup flow, but shared publication is requested through the Broker. The
Broker then resolves the configured source path, validates and compiles it, and
publishes the snapshot and absolute directory. The client does not transmit the
whole source for this ordinary publish operation. LPAC `lpacCom` receives the
path in the configuration snapshot; the `registryRead` route reads the same
`PrimaryDictSyncDirectory` registry value. A capability-free host keeps bundled
defaults. UWP/AppContainer readers never open the original external source path
or write the shared channel. Missing, inaccessible or invalid
snapshots retain the current mapping when reloading and otherwise fall back to
the bundled Jidian dictionary. Settings and the shared directory can be
published in separate revisions. A running AppContainer binds the directory
from the later configuration snapshot even if its dictionary setting is
unchanged, then reads the dictionary at the next new composition. Publishing
a new snapshot to the same directory uses the existing versioned journal.
Uninstalling dictionary data removes only this managed snapshot directory, not
the original selected file.

The user dictionary file and phrase-frequency file are authoritative Broker-owned
stores in normal production. Desktop clients still use `IQiQiDataBroker`.
`lpacCom` clients use `IQiQiWriteRelay` on the Low Reader for learning, pin,
unpin, delete and block. Input-time learning and candidate edits update memory
as before and persist later on the system thread pool. The Medium writer
serializes the authoritative file and ChangeSync snapshot/journal updates.
Neither a client destination path nor a bulk import is accepted by the Low
relay. Missing receipts are reported without automatic resubmission. The
`registryRead` and built-in routes still cannot persist writes.

After the user-data mutation, the Broker publishes the absolute read-only
channel address. It updates
`HKCU\Software\QiQiIME\UserDictSyncDirectory` and the configuration sequence in
its registry transaction, then returns the address in the configuration
snapshot. AppContainer readers with `lpacCom` obtain that snapshot through DCOM;
the `registryRead` route reads the published address from the granted schema;
the no-capability route has no shared dictionary address. A running reader
applies a newly published, replaced, or cleared address even if the preferences
did not change. If it already has an active composition, it switches at the
next new input instead of changing the current candidates. Readers still
consume published increments rather than opening the desktop source file or
creating a separate local channel.

Self-selected file transfer remains local only at the UI boundary: Settings or
Dictionary Manager may read an explicitly selected backup/import source and
write an explicitly selected backup/export destination. It sends the parsed
semantic mutations to the Broker. Custom-primary dictionary backup validation
also reads local source bytes; production restoration writes the managed primary
copy through the Broker. This is different from loading the dictionary: normal
primary/user dictionary reads use the local desktop file or a Broker-published
read-only snapshot, not a per-document COM read.
An explicitly empty address means no shared user dictionary; inaccessible or
invalid metadata/snapshots must be diagnosed, not silently treated as success.
An empty token capability list is valid. For the built-in route, synchronization
is explicitly skipped rather than reported as a failed snapshot. The
`QiQiChangeSyncTest` checks cold-start candidate order with real AppContainer
tokens: a restricted `registryRead` token reads and applies the pinned entry,
while the capability-free control keeps the bundled order. It does not grant
capabilities to installed packages or replace the real-host acceptance gate.

[change_sync](../src/common/sync/changesync.h) separates directory wakeups from the
persistent journal, version checks, and file-lock coordination. Notifications
alone are not reliable state. Global TSF compartments wake subscribers to read
once from the selected Broker/registry route; they do not carry configuration.
The no-capability route retains built-in defaults and has no remote refresh to
perform. Delivery failure or focus-dependent checks can delay observation. Do
not promise immediate cross-process consistency.

## Functional limitation notices

All Toast notifications prefer the native Windows notification API under
QiQi's own `QiQiIME.InputMethod` AppUserModelID. The MSI registers its sender
metadata and a Settings shortcut with a protocol-only activator; clicking a native
notification opens `qiqiime-settings:`. The IME never changes the host process's
AppUserModelID. Missing registration, unavailable APIs, and incompatible host
permissions fall back to the existing localized, non-activating Toast windows.
In particular, AppContainer callers cannot send under a separate desktop app's
identity, so that route uses the in-process fallback. Source/ZIP deployments
without this sender registration also retain this fallback.

User-disabled notifications, Group Policy suppression, and explicit Windows
notification drops do not trigger the fallback. Windows handles Do Not Disturb
itself: successful API submission is
not a promise that a popup was displayed. Native notifications retain the
language at send time; language changes update any active fallback windows and
apply to subsequently sent native notifications.

Windows may return `ERROR_NOT_FOUND` when reading notification settings for a
freshly registered sender. After checking QiQi's sender registration, the IME
still calls `Show` and uses its actual result rather than treating that settings
query as proof that native notification delivery is unavailable.

Functional restriction notifications follow the actual capability route:
`registryRead` without `lpacCom` reports read-only settings/user data; the
capability-free route reports default settings and unavailable personal-data
synchronization. An AppContainer that can use the Broker is not classified as
read-only merely because it is an AppContainer.

Notice language follows the configuration available on that route. A
`registryRead` host can use the configured UI language; a capability-free host
cannot read that preference and uses the built-in `Auto` setting, which follows
the Windows UI language. Different languages between those hosts are not a
translation mismatch and do not justify bypassing the capability route.

Opening Settings is an explicit action. Desktop hosts retain direct executable
launch and the registered `qiqiime-settings:` fallback. AppContainer hosts use
`Windows.System.Launcher.LaunchUriAsync` on the calling apartment rather than
`ShellExecute`, without attempting to start a desktop executable themselves.
The completion handler retains the module's COM lifetime, not the text service,
and returns any failure notice to the originating apartment. A rejected request,
failed completion, or `false` launch result is diagnosed; no submitted request
is treated as proof that a window opened. If Windows denies activation, open
QiQiIME Settings from Start; no package capability or Broker permission is added.

Separate notices distinguish an unsaved user-dictionary/phrase-frequency change,
an unreadable user dictionary or shared update, and a primary-dictionary
fallback. Primary fallback text reflects whether the previous dictionary was
retained, bundled Jidian was loaded, or only the compact built-in primary remains.
Missing enabled extra dictionaries and failed primary-snapshot publication are
also reported. A missing first-run user/frequency file, explicitly selected
`BuiltinOnly`, deferred synchronization while composing, and deliberate private
or password/PIN policies do not generate failure notices.

Persistence workers report typed failures with the original HRESULT to an
IME-owned mailbox. Only the TSF/UI thread creates Toasts; the worker does not
retain the text service or call its UI directly. Deactivation and destruction
unbind the wakeup window without invalidating the mailbox owned by pending work.
Existing notices
for auxiliary indexes, explicit save/launch failures, and new clipboard-word
failures use the same presentation. Configuration refresh reports failure after
its existing retries are exhausted.

Passive functional-limitation Toasts are throttled per process with a monotonic
clock. The Settings Feedback page controls the repeat interval: every time, five
minutes, one hour, or twenty-four hours. The default is twenty-four hours. All
passive notices in one process share this interval, preventing several fallback
or synchronization failures from producing a burst. Explicit user-action failures
such as quick-setting save, settings launch, and clipboard add-word failures are
not throttled. Explicit candidate pin/delete/block failures (`Ctrl+digit`,
`Ctrl+Shift+digit`, and `Ctrl+Delete`) are also not throttled, including synchronous
read-only failures and later Broker persistence failures. Prediction callbacks
do not edit the dictionary or show notices; private/password policies still
silently disable learning and dictionary edits.
Native and fallback presentation share the same process gate.
No registry or cross-process state is used; the clock naturally resets when the
process exits. Toasts do not grant any new file, registry, Broker, or package
capability permissions, and do not contain dictionary words, clipboard contents,
or typed text.
Language-only configuration changes do not reload external dictionaries. A
temporary user-dictionary synchronization lock conflict is diagnosed without
showing a passive dictionary-unavailable Toast; later synchronization can retry.

`QiQiSettingsMessageTest` covers native preference, suppression, fallback, XML
escaping, and localized messages without sending real system notifications.
`QiQiNotificationTest` runs the isolated service capability, asynchronous
write-failure, and notification-reentrancy cases without the full UI suite.
`qiqi_settings_test --native-toast-smoke` checks the real Windows API using a
uniquely named temporary Start menu shortcut and private test AppUserModelID
registration.
It requires exactly one notification in that identity's history, then removes
the private notification, shortcut, and registration. It returns 77 when the current session
suppresses or does not support native notifications. Normal regression suites
inject the native sender so they do not fill the user's notification center.
Use `--native-toast-preview` instead to keep a Chinese read-only preview in the
private notification history for eight seconds before the same automatic cleanup.
Windows still controls the popup duration.

## Dictionary data loading

Registration attempts to precompile bundled dictionaries into adjacent `.qdict`
files. Runtime loading validates caches against format and source size/time.
It can probe or attempt local-cache writes; no blanket "sandbox never writes"
claim is made. Read, compile, write, allocation, and mapping can fail separately.

Read-only file mappings may share underlying file pages, while each process
retains its own objects and heap allocations. In-memory fallback is available
only when usable binary data was produced; it cannot recover an unreadable source
or guarantee dictionary availability.

Full-code practice uses the shared `data\full.idx` alongside the bundled
dictionaries. Normal input does not open this file. When practice is enabled,
the engine opens the installed file with read access, validates its version
and pinned payload, and retains a read-only mapping. MSI's existing inherited
read/execute access covers this file; no extra capabilities or write grants are
used. A missing or denied file leaves the host in its previous input mode and
reports the failure. The AppContainer sync fixture checks both readable and
denied cases with a real container token; it is not a real-app acceptance test.

The optional leading-`z` pinyin lookup and single-character pinyin hints use
the same policy for `data\pinyin.idx`. It needs no network, extra capability or
write access.
If the index cannot be read or verified, the host reports the error and keeps
the previous leading-`z` behavior or leaves the candidate hint disabled. The
AppContainer fixture also verifies this fallback, read-only lookup, and denied
writes for the pinyin index.

The optional Wubi split hint maps `data\wubisplit.tsv` read-only
under the same inherited data-directory access. If it cannot be opened or
validated, only the split hint is unavailable; pinyin lookup is unchanged.

Candidate character-set filtering uses the shared `data\charset.idx`. The IME
opens and maps this 16 KiB bitmap only after selecting GB2312 or GBK, validates
its pinned payload, and never writes it. Missing or denied access retains the
previous effective setting and reports the original result. CJK membership is
applied before candidate limits and paging; non-CJK characters remain unchanged.
The AppContainer fixture covers readable and denied access without granting a
new capability.

Wubi output supports Simplified Chinese (the default) and Traditional Chinese,
using the same shared read-only layout for `data\conv.idx`. The IME does not
write the index, grant new access, or modify dictionary files. If loading fails,
it reports the error and retains the previous effective output; on startup
without a usable index, it outputs the original dictionary text.
The AppContainer fixture exercises both readable and denied index access.

## Diagnostics and input restrictions

Use the [log monitor or ETW tools](log.md), not the settings executable, to capture
diagnostics. Distinguish provider registration, event write failures, consumer
permissions, and capture loss. Do not elevate the tested host to obtain events.

The [restricted-input policy](restricted.md) is already implemented, including
password/PIN temporary English mode and private-scope persistence suppression.
It remains dependent on host signals; a working AppContainer sharing channel
does not validate password controls or secure-desktop support.

## Validation checklist

1. Record the actual host/version, Windows version, PID, architecture, and token.
2. Confirm the loaded DLL version/path, Broker registration, effective
   DLL/data/channel permissions, and whether the host can activate the Broker.
   Check registry maintenance and registration-time precompilation separately.
3. Exercise bundled dictionaries, Broker snapshot/address reads,
   snapshots/increments, dictionary path changes, configuration reads, and
   notifications. Separate readable data from successful write-back.
4. Test composition, focus, deactivation/reactivation, context removal, and
   restricted/ordinary fields in that application.
5. Retain actual HRESULT/Win32 failures and mark uncovered cases explicitly.
   General desktop success, mocks, or dedicated container processes are not
   substitutes for a real application loading the IME.

The [synchronization tests](../tests/common/sync.cpp) include controlled
AppContainer read/notify/locking and denied-write scenarios. Broader host evidence
belongs in the [host test records](hosts.md); do not infer universal compatibility.
Review paths and exported diagnostics for personal information before sharing.

## References

- [AppContainer isolation](https://learn.microsoft.com/en-us/windows/win32/secauthz/appcontainer-isolation)
- [Installation](install.md)
- [Configuration Broker](config-broker.md)
- [Configuration and sharing implementation](../src/common/config/config.cpp)
- [Dictionary synchronization implementation](../src/ime/engine/dictutil.cpp)
