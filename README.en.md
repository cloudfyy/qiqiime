# QiQi Wubi IME

[简体中文](README.md) | English

[Website](https://cloudfyy.github.io/qiqiime/?lang=en) |
[Download & install](https://cloudfyy.github.io/qiqiime/install.html?lang=en)

QiQiIME is an open-source **Wubi 86** input method for Windows, built in C++ on
the native Text Services Framework (TSF).

## Downloads and supported systems

Download installers from [GitHub Releases](https://github.com/cloudfyy/qiqiime/releases).
The source version is **1.3.6**, with release tag `v1.3.6`, and
changes recorded in the [release notes](docs/release-notes.md). Release CI
rebuilds, tests, and packages the tagged source. Until `v1.3.6` publishes,
the `v1.3.5` release assets remain available.
Historical tags and assets remain unchanged.
The files actually attached to a release are authoritative; a tag alone does not
mean that its build or publication succeeded.

| System | Installer |
| --- | --- |
| Windows 11 x64 | `win-x64` MSI |
| Windows 10 22H2 x64 | `win-x64` MSI |
| Windows 10 22H2 x86 | `win-x86` MSI |

The x64 installer includes both native x64 and x86 components for WOW64
applications. Choose the installer by **operating-system architecture**, not by
the architecture of an individual application. Native ARM64 components are not
provided. Release builds statically link the MSVC runtime.

Read the [installation guide](https://github.com/cloudfyy/qiqiime/blob/main/docs/install.md)
and [release notes](https://github.com/cloudfyy/qiqiime/blob/main/docs/release-notes.md)
before installing or upgrading. The development, logging, metrics, restricted-input,
and AppContainer guides are available in English.

## Features

- **1.3.6 Chinese output and offline lookup:** Choose Simplified Chinese
  (default) or Traditional Chinese. Optional features include full-code practice,
  phrase-character selection, leading-`z` pinyin lookup, and Caps Lock switching.
  Settings labels and AppContainer diagnostics have also been improved.
- **1.3.5 Wubi and Settings improvements:** Choose from three Space/Enter
  behaviors or enable strict single-character candidates, with existing defaults
  unchanged. Standalone tools honor the saved UI language, Settings previews
  installed candidate fonts, and saving uses the draft's own base revision to
  avoid overwriting newer configuration.
- **1.3.4 AppContainer config-routing patch:** Select the
  configuration source from token capabilities before any DCOM activation.
  `lpacCom` uses the Broker, `registryRead` alone uses the read-only registry,
  and no capability uses built-in settings, skins, and available bundled/core
  dictionaries. The local routes remain read-only and do not change IME FSM
  transitions.
- **1.3.3 Shell compatibility patch (pending release):** Fix the
  AppContainer indicator menu and expose only the active Searchbox candidate
  page while preserving desktop and ordinary UILess paging. Host selections are
  mapped back to global candidate indices. Log Monitor now redraws status text
  only when it changes and documents local eviction versus ETW loss and
  allocation failures.
- **1.3.2 AppContainer Broker patch (pending release):** Broker DCOM
  registration now grants package-aware access, launch, and read/execute
  permissions for the installed Search package, the Broker, and both native
  proxies. During testing, same-user AppContainer callers can exercise Read,
  Save, Reset, and Publish while other users remain denied. Real
  AppContainer activation and Feedback Hub skin-refresh acceptance are still
  required before release.
- **1.3.1 emergency fix:** The Broker DCOM AccessPermission and
  LaunchPermission now use valid, separate rights masks, so Windows can activate
  the configuration server. Settings, Dictionary Manager, and IME paths retain
  real Broker/thread-pool/cache/save HRESULTs instead of replacing
  `0x80040153` with `0x8000FFFF`.
- **New in 1.3.0:** A dedicated signed-out-of-process configuration Broker is
  the single HKCU owner for desktop, UWP, Full Trust, and LPAC clients. The
  release adds CAS saves, transactional skin/config commits, x86/x64 DCOM
  proxies, process/session identity checks, durable commit lineage, structured
  cross-process ETW activities, and Log Monitor trace filtering/tree display.
- **1.2.1 emergency fix:** Settings and Dictionary Manager no longer require
  `miniz.dll`; x64/x86 builds enforce static vcpkg Miniz and release packaging
  rejects dynamic linkage. This does not change input behavior, configuration,
  or user-dictionary formats.
- **New in 1.2.0:** Settings and Dictionary Manager share complete ZIP
  backup/restore; candidate skins and fonts are configurable without recoloring
  the host process; Shortcuts/About are rightmost Settings pages; and the IME
  activates the standalone Settings EXE through a neutral common bridge instead
  of linking the Settings tool UI.
- Jidian Wubi 86 and Haifeng dictionaries, an optional modern vocabulary
  extension, and custom UTF-8 text, supported Rime dictionary YAML, or compiled
  `.qdict` dictionaries.
- Custom user phrases, phrase pinning and suppression, optional recent-selection
  ordering, and a dictionary manager with import, export, and portable `.zip`
  backup/restore. Complete ZIP backups include configuration JSON, user
  dictionary rules, phrase ordering, and an optional custom primary dictionary;
  legacy `.qbak` files are no longer accepted.
  The first list column contains selection checkboxes; Ctrl/Shift selection and
  Ctrl+A also work. Use Delete or the toolbar/menu command to process all selected
  records. The Action column shares one position between Edit and Save and has a
  separate row-only Delete button that does not delete other checked rows.
  User entries are removed; system entries are suppressed rather than changing
  their dictionary files. Pin, suppression and ordering records retain their
  existing unpin, restore and remove-order semantics. Save or cancel an active
  edit before deleting. Partial failures report counts and the actual HRESULT.
  **File → User Entry Import Sources** shows source filenames, import times/counts, linked
  and protected entry counts. Rename a display label or forget a source record
  without deleting words. Within one user dictionary, repeat detection uses the
  original filename (case-insensitive) plus SHA-256 of normalized valid entries,
  preserving per-code word order; directory, BOM, line-ending and comment changes
  do not create another source. Display labels are separate from stable source IDs.
  Versioned metadata is stored separately beside the user dictionary as
  `user_dict.qsrc` (or the custom user dictionary basename with a `.qsrc` extension).
  Dictionary and metadata share the same writer lock and use atomic replacement;
  complete ZIP backup and merge/replace restore retain `.qsrc` as a separate entry.
  Filtered text exports
  contain only words. Legacy/unknown and manually changed entries are protected;
  external dictionary edits retaining metadata conservatively protect current words.
  Forgetting sources never deletes words; after the last source is forgotten, the
  sidecar records that the words remain protected. Embedded-comment metadata from
  an earlier unreleased format is not migrated. Live theme,
  high-contrast, text-scale and DPI updates preserve source selection and name drafts.
  Selecting dictionary-data removal during uninstall also removes `.qsrc`.
  Source-based word deletion remains deferred.
  Settings' replacement system primary dictionary is selected, validated and
  compiled by a desktop process. A managed
  `primary_dict.qdict.sync\snapshot.qdict` channel lets AppContainer/LPAC readers
  use it through the Broker or a registry-published read-only directory without
  opening the original external path. The replacement is not merged into the
  user dictionary and does not create import-source `.qsrc` records. Missing,
  inaccessible or invalid snapshots keep an existing mapping, and initial
  failures fall back to the bundled dictionary. Uninstall removes only the
  managed snapshot, never the original external file.
- Optional four-code unique-candidate commit, fifth-key commit, empty-code
  clearing, wildcard lookup, code hints, and a `z`-prefixed temporary English mode.
- **Leading `z` pinyin lookup** (off by default, under Settings → Input):
  type `zni` to find standalone characters such as `你` with their longest code
  in the active Wubi dictionaries. `(-)` means no code is available. Use
  toneless pinyin and `v` for `ü`; Space, Enter or a digit selects a character
  and returns to Wubi. Esc cancels. Leading `z` still defaults to temporary
  English, and `z` within a Wubi code remains a wildcard.
- **Full-code practice** (off by default, under Settings → Candidates) accepts
  only verified exact encodings already in the active dictionaries, including
  three-key full codes such as `vbg` for 好. Practice hides abbreviations,
  completion results, wildcards, and unverified aliases without changing
  dictionaries or saved completion preferences. Temporary English, punctuation,
  and raw-code commits are unchanged. The shared `data\full.idx` is mapped only
  when enabling practice. A missing, invalid, or unreadable index prevents
  enabling practice; ordinary input does not depend on it.
- Chinese/English, full-width/half-width, and Chinese/English punctuation modes.
- **Optional Caps Lock switch** (off by default, under Settings → Input): a
  standalone Caps Lock press toggles Chinese/English once and follows the
  unfinished-input setting. A Shift tap remains independent. Holding Shift first
  prevents the Caps Lock toggle; pressing Shift while still holding Caps Lock
  does not toggle a second time. Wubi ignores Windows Caps Lock when enabled,
  while English still follows Windows. The IME does not reset the system lock state.
- **Unfinished input:** Commit raw code (default) or Discard unfinished input
  applies when leaving an input field or window, switching to English mode,
  or switching to another IME or keyboard layout. Only the still-owned
  composition range is affected. Host-first termination applies the same policy
  inside its authorized TSF callback; ordinary text is not deleted afterward.
- Horizontal or vertical candidates, a language-bar/tray menu, and an optional
  floating status bar, with DPI, theme, and high-contrast support.
  When following the system, candidates and their Settings preview use App mode,
  as do standalone tools and the floating status bar. IME custom menus retain
  Windows mode. Windows system-surface detection is deferred.
- Candidate owner-window deferral and retry, host-aware DPI scaling, and native
  UI Automation/Narrator support for the candidate list. TSF UILess presentation
  follows host-controlled visibility, update flags, document association, and
  negotiated Begin/Update/End lifecycle without an unnegotiated popup fallback.
- Standalone settings, dictionary manager, and local ETW log-monitor tools.
  Settings and tool interfaces support Simplified Chinese and English.
- The standalone Settings window has seven pages: Input, Dictionary, Candidates,
  Display, Feedback, Shortcuts, and About. Candidate skin, candidate-only font,
  and the compact preview are grouped at the bottom of the Candidates page.
  Font filtering accepts installed scalable horizontal Chinese fonts, including
  current-user installations, and falls back when a saved font is unavailable.
- The IME activates or launches the standalone `QiQiIMESettings.exe`; the Settings
  UI is not linked into host processes. The separate tool saves to the shared
  registry configuration and uses the existing TSF notification path to reload.
- Selectable system/light/dark/high-contrast themes and 100–200% text for Settings,
  the IME-drawn candidate popup, Dictionary Manager and Log Monitor main windows,
  and custom menus, plus Comfort mode with larger targets.
  Both tools follow saved Settings preferences; host/system-rendered UI remains
  outside our appearance control.
  See [display and accessibility](docs/accessibility.md) for scope and controls.
- Uninstall keeps personal data by default. The 1.1.2 MSI wizard separates
  settings and dictionary-data choices, reports restart-pending cleanup, and
  checks it before reinstalling. ZIP retains its existing `-RemoveUserData`
  cleanup. External source dictionaries, exports, backups and other users'
  data are preserved; see the [installation guide](docs/install.md).
- Local dictionary and configuration sharing between desktop and AppContainer
  instances; this is **not cloud synchronization**.

Some applications render their own TSF candidate UI. Compatibility and candidate
positioning depend on the host. See the
[host test records](https://github.com/cloudfyy/qiqiime/blob/main/docs/hosts.md)
for actual evidence and known limitations.

## Quick start

1. Back up existing settings and user dictionaries before upgrading.
2. Download the matching architecture and preferred installer language from the
   official release. Installation and removal require administrator permissions.
3. Install, reopen your application, and use **Win + Space** to select QiQi Wubi 86.
4. Type `wqiy` in Chinese mode to select or commit `你`.

The Start menu's **QiQiIME** folder provides settings, the dictionary manager,
and the log monitor. Daily typing normally does not require administrator rights.
If an application still uses an old DLL after an upgrade, save your work and
sign out and back in, or restart Windows.

| Shortcut | Action |
| --- | --- |
| `Shift` tap or `Ctrl + Space` | Toggle Chinese/English |
| `Shift + Space` | Toggle full-width/half-width |
| `Ctrl + .` | Toggle Chinese/English punctuation |
| `Space` | Commit the highlighted Wubi candidate by default; commit temporary English text |
| `1` through `9` | Select a candidate in Wubi composition |
| `Enter` | Commit the raw Wubi code by default; commit temporary English text |
| `-` / `=` or `PageUp` / `PageDown` | Previous/next candidate page |
| `Ctrl + =` | Read a suitable clipboard phrase and add it to the user dictionary |
| `Ctrl + 1` through `9` | Pin a candidate |
| `Ctrl + Delete` or `Ctrl + Shift + 1` through `9` | Remove a user phrase or suppress a dictionary entry |

Some shortcuts depend on settings and input context. Password/PIN recognition is
not guaranteed in every host. Use a system keyboard layout or another verified
input method for sensitive fields. Windows sign-in and the secure desktop are
outside the verified support scope.

**Code completion** (`enable_code_completion`) is enabled by default. Disable it
on the settings window's **Candidates** page to show only exact code matches,
including valid one-, two-, and three-letter short codes. This option is independent
of progressive code hints and does not change `z` wildcard queries or temporary English.

**Single-character mode** is off by default. Enable it on the **Candidates** page
to hide multi-character entries from exact, completion and wildcard results,
including user and pinned phrases, without changing the dictionary. Unique
four-code auto-commit uses the filtered exact matches. Temporary English,
punctuation keys, and dictionary editing are unchanged.

**Chinese output** under **Settings → Input** offers Simplified Chinese (the
default) or Traditional Chinese. Wubi candidates and
commits use the same offline conversion from [OpenCC data](./THIRD_PARTY_NOTICES.md#opencc-simplifiedtraditional-conversion-data).
Identical outputs appear once, but four-code auto-commit still counts original
exact matches. Dictionaries, raw codes, pinyin lookup, and temporary English are
unchanged.

In **Settings → Input → Space/Enter in Wubi**, choose **Space: Select / Enter: Code**
(default), **Space: Select / Enter: Clear**, or **Enter: Select / Space: Clear**.
**Code** commits the raw input, and **Clear** is equivalent to `Esc`. If there is no candidate,
the selection key follows the existing auto-clear setting: clear the composition
when enabled, or commit the raw code otherwise. The option applies only to
unmodified keys during Wubi composition.

## Privacy

Typing and dictionary lookup run locally. The current application does not
implement cloud conversion, automatic telemetry upload, or automatic update
downloads. User dictionaries, recent-selection records, caches, and backups can
contain sensitive information. AppContainer sharing also involves local read
permissions beyond the current process.

Read the [Privacy policy](PRIVACY.md) for storage, clipboard access, diagnostic
capture, local sharing, and data retained after uninstalling. Do not post raw
logs, dictionaries, or backups in public issues.

## Code signing policy

**SignPath signing is not currently configured. This repository does not claim
SignPath approval, sponsorship, or that its release files have been signed.**

See the [Code signing policy](CODE_SIGNING.md) for status, responsibilities,
intended scope, and requirements before enabling signing. A trusted signature
does not guarantee that SmartScreen will immediately recognize a new release.
Never disable security protection just to install the application.

## Building from source

Requirements include Windows, Visual Studio's C++ desktop workload and x64/x86
build tools, a Windows SDK, CMake 4.4.4 or newer, and vcpkg with `ms-gsl`,
`nlohmann-json`, and `miniz`.
The default presets target Visual Studio 2026 and use `/std:c++latest`; other
generators require separate validation.

From a PowerShell terminal in the repository root:

```powershell
# Build and test both architectures; does not create installers.
powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1

# Intentionally repeat a previously validated build without running CTest.
powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1 -SkipTests

# Explicitly create release packages (also requires .NET and WiX).
powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1 -Package
```

For MSI downloads, installation, upgrades, removal, and common questions, follow the
[installation guide](https://github.com/cloudfyy/qiqiime/blob/main/docs/install.md).
Do not move a registered DLL or use manual registration scripts to uninstall an
MSI-managed installation. See the
[development guide](https://github.com/cloudfyy/qiqiime/blob/main/docs/dev.md)
for tests and build details.

## License and third-party material

QiQiIME's original code is licensed under [GNU GPL version 3 or any later version](LICENSE)
(`GPL-3.0-or-later`). Original source files, tests, scripts, and comment-capable
build files identify their copyright and license with SPDX headers. JSON
configuration files remain covered by this project-level license without adding
invalid JSON comments. Dictionaries and third-party
code retain their own licenses; see [Third-party notices](THIRD_PARTY_NOTICES.md)
and the complete texts in [licenses](licenses/).
Both Jidian conversions exactly match a pinned Apache-2.0 upstream snapshot;
the notices record source hashes, conversion rules, and an offline verification
command. The Haifeng dictionary also retains its complete BSD notice in its header.

For bug reports, use [GitHub Issues](https://github.com/cloudfyy/qiqiime/issues).
Include the Windows version/architecture, application, release version, and
reproduction steps, without private input or unredacted diagnostic files.
