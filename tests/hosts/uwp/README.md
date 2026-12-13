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
