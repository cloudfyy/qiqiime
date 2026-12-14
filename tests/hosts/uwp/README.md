# Packaged UWP test hosts

The three x64 AppContainer applications share the XAML input box, legacy Search
Contract probe, synthetic fixtures, and diagnostics. They can be installed
side by side and are not part of the production installer or ordinary CTest.

| Profile | Manifest capabilities | Expected QiQi configuration route | Icon |
|---|---|---|---|
| [zero](zero/app.psd1) | Neither `lpacCom` nor `registryRead` | Built-in defaults and bundled candidate ordering | Lock |
| [com](com/app.psd1) | `lpacCom` only | Broker, when the installed Broker permits access | Linked nodes |
| [reg](reg/app.psd1) | `registryRead` only | Read-only registry, when the key is readable | Registry tree |

The shared manifest uses the same legacy `windows.search` extension in every
profile. Its events do not prove a direct TSF search-candidate query. When the
legacy pane is unavailable, the host still accepts ordinary IME input and
provides its synthetic checks.

## Build and install

From the repository root:

```powershell
tests\hosts\uwp\Package.ps1
tests\hosts\uwp\Install.ps1
```

`Package.ps1` builds all three by default; `-Profile com` builds only that profile.
It reuses one C++/WinRT projection and shared compiled host sources, generates
each icon and manifest, and verifies the signed MSIX with [Check.ps1](Check.ps1).
Outputs are `dist\test-hosts\uwp-zero-<version>.msix`,
`uwp-com-<version>.msix`, and `uwp-reg-<version>.msix`. These package identities
are separate from the older single-profile test host.

Use VS 2022 or 2026 with the desktop C++ workload, Windows SDK 10.0.26100.0
with C++/WinRT, MakePri, MakeAppx and SignTool, and CMake 4.x. The Visual Studio
C++ UWP workload is not required.

The shared public certificate is [dev.cer](dev.cer). The matching signing key
must already be present in `Cert:\CurrentUser\My`. An external PFX can be used
with `-CertificatePath` and `-CertificatePassword`; keep it out of the
repository. `-SkipSigning` produces validated but non-installable MSIX files.
`-RotateDevelopmentCertificate` deliberately replaces the shared developer
certificate, including the one used by the Full Trust host.

Installation needs elevation only to add the public certificate to
`Cert:\LocalMachine\TrustedPeople` when it is not already trusted. It does not
change production registry, directory, or Broker permissions. `Install.ps1`
installs all three profiles by default, validating every selected package before
trusting the certificate or installing any app. Installation is sequential, not
transactional: an OS installation failure stops the script, but does not remove
profiles already installed successfully.

Use `-Profile zero`, `-Profile com`, or `-Profile reg` for one application.
An explicit `-PackagePath` also requires one of these individual profiles.
To remove an individual app while retaining the certificate and the other profiles:

```powershell
tests\hosts\uwp\Remove.ps1 -Profile com
```

The isolated `QiQiUwpInstallScriptTest` checks defaults, single-profile/custom-path
installation and all-package preflight failure without trusting certificates or
registering real apps.

## Standalone Low/Medium COM activation test

The opt-in `activation` profile uses a separate `lpacCom` package, CLSID and
AppID. Neither side probes or modifies the installed IME Broker, its store, or
machine-wide DCOM restrictions. The test server returns only a synthetic
record containing its PID, integrity RID and elevation state over `IStream`.
There is no custom proxy or IME input field.

Build and install just the activation client from the repository root:

```powershell
.\tests\hosts\uwp\Package.ps1 -Profile activation
.\tests\hosts\uwp\Install.ps1 -Profile activation
```

From an elevated PowerShell for the same account, preview and register the
dedicated test server. It stages the executable under its own Program Files
directory and grants local access/activation and file read/execute to this
test package only, in addition to the normal desktop principals.

```powershell
.\tests\hosts\uwp\activation\Setup.ps1 -Action Register -WhatIf
.\tests\hosts\uwp\activation\Setup.ps1 -Action Register
```

Run both arms unelevated with that registration unchanged:

1. **UWP first:** Start **QiQi UWP Activation Test**, verify `token match=true`,
   and click **Probe Test Server**. Record `create`, `read`, PID and integrity
   RID. The Low control requires a successful read from an unelevated server
   with RID `4096`.
2. **Desktop first:** Keep that UWP window open. In normal PowerShell run:

   ```powershell
   .\tests\hosts\uwp\activation\Setup.ps1 -Action Stop
   & "$env:ProgramFiles\QiQi UWP Activation Test\QiQiUwpActivationServer.exe" --probe
   ```

   The desktop command must report `create=0x00000000`, `read=0x00000000`
   and `integrity_rid=8192`. Click **Probe Test Server** again before the
   five-minute test-server timeout. Success on the **same Medium PID**
   demonstrates that this packaged client can activate a Medium server.
   If `create=0x80070005` after a valid Low control, record the matching
   Windows DistributedCOM event for the test class. If both arms fail,
   or the second arm reaches a different PID, do not infer a Medium policy
   from those results.

Close the activation client and run `Setup.ps1 -Action Stop` before running
`Setup.ps1 -Action Unregister` from the elevated shell. Remove only the test
package with `.\tests\hosts\uwp\Remove.ps1 -Profile activation`. The default
build and install still select only `zero`, `com`, and `reg`.

### Packaged write-relay acceptance

Use a **disposable Windows VM with no QiQiIME installation or Broker
registration**. The experimental registration uses the normal Broker CLSIDs
with a private test subkey; it must not replace an installed Broker. This is a
separate check from **Probe Test Server**, which still exercises only the
independent `IStream` server. Do not invoke that server's setup for this check.
Staged write requests use the isolated frame domain. An installed Broker
rejects them rather than applying the probe to the real user store.

Build the root x64 Release targets `qiqi_broker_test` and `qiqi_broker_probe`
and install the updated `activation` profile using the commands above. If an
older copy of that profile is present, package it with a higher `-PackageVersion`.
From the repository root in an elevated PowerShell for the same VM user:

```powershell
. .\tests\broker\helpers.ps1
Assert-QiQiBrokerMachineRegistrationAbsent -FailurePrefix 'Clean VM required:'
if (Test-QiQiBrokerRegistrationPresent -Hive CurrentUser) {
    throw 'Clean VM required: per-user Broker registration exists.'
}
$fixture = Join-Path $env:ProgramFiles 'QiQi UWP Write Relay Test'
if (Test-Path -LiteralPath $fixture) { throw 'Fixture directory already exists.' }
$null = New-Item -ItemType Directory -Path $fixture
$release = Join-Path (Get-Location) 'build\x64\Release'
foreach ($name in 'QiQiIMEConfigBroker.exe', 'QiQiIMEConfigBrokerLow.exe',
    'QiQiIMEConfigProxy.dll', 'QiQiIMEBrokerLauncher.exe') {
    Copy-Item -LiteralPath (Join-Path $release $name) -Destination $fixture
}
$key = 'Software\QiQiIME_BrokerPull_' + [guid]::NewGuid().ToString('N')
$register = Start-Process -FilePath (Join-Path $fixture 'QiQiIMEConfigBroker.exe') `
    -ArgumentList @('--register', "--store-subkey=$key") -Wait -PassThru
if ($register.ExitCode -ne 0) { throw "Fixture registration failed: $($register.ExitCode)." }
$key # Copy this exact subkey to the unelevated shell.
```

Launch the updated activation app once before staging. If `LocalState` does not
exist yet, click the write probe once without a request: opening its test
`LocalState` creates it, and the missing request stops the probe before COM.
In normal, unelevated PowerShell, set `$key` to the printed value and run:

```powershell
$package = Get-AppxPackage -Name 'Cloudfyy.QiQiUwp.activation'
if (!$package) { throw 'Install the activation test package first.' }
$localState = Join-Path $env:LOCALAPPDATA "Packages\$($package.PackageFamilyName)\LocalState"
if (!(Test-Path -LiteralPath $localState -PathType Container)) { throw 'Launch the test app first.' }
$probe = '.\build\x64\Release\qiqi_broker_test.exe'
& $probe '--seed-quick-settings' $key
if ($LASTEXITCODE -ne 0) { throw 'Could not enable the isolated write probe.' }
& $probe '--stage-uwp-write' $key $localState
if ($LASTEXITCODE -ne 0) { throw 'Could not stage the test request.' }
$fixture = Join-Path $env:ProgramFiles 'QiQi UWP Write Relay Test'
Start-Process -FilePath (Join-Path $fixture 'QiQiIMEBrokerLauncher.exe') `
    -ArgumentList "--store-subkey=$key"
```

The opt-in above updates only the GUID-suffixed fixture. It does not create a
login entry or enable writes to the installed store.

1. Before submitting, verify that the desktop `QiQiIMEConfigBroker.exe` is not
   running. Open **QiQi UWP Activation Test**, confirm `token match=true`, and
   click **Probe Write Relay (clean VM)**. It reads only the staged request in
   the test package's `LocalState`. It reports the actual COM `create` and
   `submit` HRESULTs and, when delivered, saves a bounded receipt. A successful
   `submit` alone does not establish that a write committed.
2. Run `& $probe '--verify-uwp-write' $key $localState`. It must validate the
   request ID, operation and commit result, and independently read back both
   changed fields at exactly one new revision. This also checks that the cold
   writer started and persisted the batch.
3. Without re-staging, click the button again and run
   `& $probe '--verify-uwp-stale' $key $localState`. The fresh receipt must
   report `ERROR_REVISION_MISMATCH` and the store must be unchanged. The app
   clears the previous receipt before each attempt, so a failed COM call cannot
   accidentally verify against an old reply.

### Packaged dictionary write checks

Use the updated native test tool and both Broker executables from the same
build. The activation package forwards the staged bytes unchanged, so an
installed activation test app with **Probe Write Relay (clean VM)** does not
need repackaging for these operations. Start the isolated Launcher as above.

Run the following sequence with the final argument set to `learn`, `pin`,
`unpin`, `delete`, then `block` (in that order). Stage, click **Probe Write
Relay (clean VM)** once, and verify the receipt before staging the next case:

```powershell
& $probe '--stage-uwp-write' $key $localState 'learn'
if ($LASTEXITCODE -ne 0) { throw 'Could not stage the dictionary request.' }
# Click Probe Write Relay (clean VM) and wait for Receipt saved.
& $probe '--verify-uwp-write' $key $localState
if ($LASTEXITCODE -ne 0) { throw 'Dictionary receipt or persisted state did not match.' }
```

The verifier reopens the private store. `learn` must match the returned phrase
frequency version; the edits must respectively leave a pinned entry, preserve
it without the pin, remove it, and leave a block marker. `--verify-uwp-stale`
is only for the quick-settings replay. These checks never use the configured
user dictionary or the default phrase frequency file.

The optional `menu` staging argument checks all five allowlisted quick-setting
fields in a single revision. Submit and verify it like the original two-field
request. It uses the same private store and does not touch the installed IME.

Keep the `create`/`submit` HRESULTs and Broker trace for any failure; do not
loosen AppID, package, or machine-wide permissions to make the fixture pass.
Restore the disposable VM snapshot when finished. The desktop
`QiQiConfigBrokerWritePullTest` exercises the same staged bytes and verifier
with the native Low fixture; it is **not** proof of packaged DCOM.

## Runtime acceptance

For each application launched from Start:

1. Check `AppContainer=true` and `token match=true`. The host reads the actual
   token for `lpacCom` and `registryRead`; successful packaging does not prove
   that Windows granted them.
2. Click **Probe Config Access**. It reports direct Broker HRESULTs and the
   read-only registry probe separately. Named capabilities select a route but
   do not grant access to a particular Broker or registry key. A denial on an
   allowed route is not reported as success.
3. Use a synthetic pinned phrase. The zero profile should retain bundled order;
   the other profiles should use the pinned order only if their respective
   configuration and shared snapshot reads succeed. Do not grant broader rights
   to make a no-capability test pass.

The UI and logs report only diagnostics, not entered text, queries, candidates,
clipboard contents, window titles, or filesystem paths. Each app has its own
`LocalState\qiqi-appcontainer-host.log`. The independent
[`registryRead` regression](../../../docs/uwp.md#dictionaries-and-synchronization)
and [permission hosts](../grpperm/README.md) remain available for comparison.

### Installed Broker startup order

Use the installed build with **both** Broker executable names and the updated
`com` profile. Run as the normal desktop user. Before each arm close Settings
and other clients that could activate a Broker, run the installed desktop EXE
with `--shutdown-all`, and verify neither Broker is running. An unexpected
activation during setup invalidates that arm.

| Arm | First activation | Second activation |
| --- | --- | --- |
| Desktop first | Open QiQiIME Settings. Record the PID of `QiQiIMEConfigBroker.exe`; the Low EXE should not be running yet. | Launch the `com` host and click **Probe Config Access**. Record the new `QiQiIMEConfigBrokerLow.exe` PID; the desktop PID must not change. |
| UWP first | Launch the `com` host and click **Probe Config Access**. Record the Low PID; the desktop EXE should not be running yet. | Open Settings. Record the desktop PID and check that the Low PID has not changed. |

In both arms the UWP probe must report `create=0x00000000` and
`read=0x00000000`. With both endpoints running, save a changed test setting in
Settings and probe again in the **same UWP window**. The revision must advance
to the desktop commit revision, and both PIDs must remain the same. Restore
the original setting after testing. `blanket=0x80004001` is expected from this
probe. The x86-to-x64 desktop DCOM test covers the same startup orders with
isolated test processes; it is not a substitute for these packaged UWP runs.
