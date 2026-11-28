# MinGW-w64 input test hosts

Unpackaged native Windows input hosts built from the same source with x64 and
x86 MinGW-w64 GCC. Each window identifies its actual architecture and provides
initially empty single-line EDIT, multi-line EDIT, and multi-line RichEdit
controls, plus a **Clear all** button. Use Tab/Shift+Tab or a click to switch
fields and Alt+Tab to test application focus changes.

This standalone project does not build or install QiQiIME, modify its settings,
or require MSIX, Visual Studio, vcpkg, or MinGW runtime DLLs beside the EXE.
It reuses the repository's Win32 RAII wrappers. Diagnostics contain only fixed
failure descriptions and Win32 error codes, never entered text or candidates.

## Build both architectures

Prerequisites: CMake 4.0+, PowerShell, and both MinGW-w64 GCC toolchains with
`g++.exe` and `mingw32-make.exe`. Supply their **bin directories**, not MSYS
`usr\bin`. Portable WinLibs toolchains can be unpacked into:

- `build\toolchains\mingw\x64\mingw64`
- `build\toolchains\mingw\x86\mingw32`

These repository-local locations and the usual MSYS2 MinGW bin directories
are detected automatically. The script does not download or install toolchains
and restores its process PATH after each architecture.

From the repository root:

```powershell
tests\hosts\mingw\Build.ps1
```

For toolchains elsewhere:

```powershell
tests\hosts\mingw\Build.ps1 `
  -Mingw64Bin 'C:\tools\mingw64\bin' `
  -Mingw32Bin 'C:\tools\mingw32\bin'
```

Use `-Architecture x64` or `-Architecture x86` to build only one host.
The default configuration is Release; `-Configuration Debug` is also supported.

Executables:

- `build\hosts\mingw\x64\QiQiImeMinGWHost-x64.exe`
- `build\hosts\mingw\x86\QiQiImeMinGWHost-x86.exe`

Both link the GCC/C++ runtime statically; Windows system DLLs remain required.
No installer or package is generated.

## Input checks

Launch each EXE normally, select the installed QiQiIME with Win+Space, and test
all three input fields. Check composition, Space/number selection, Escape,
Backspace, punctuation, multiline Enter, focus switching, and reopening the
window. The two multiline fields should accept Enter rather than activate
**Clear all**.

For predictable candidates, optionally select
[the synthetic custom dictionary](../../custom-test-dict.txt) in QiQi Settings:
`bbbb` exercises paging, `eeee` long candidates, and `ffff` supplementary Unicode.
The host does not load or select that dictionary automatically. Follow the
[host lifecycle guide](../../../docs/hosts.md) for detailed manual acceptance.
Do not use real business text.

The build script runs `QiQiMinGWInputSmokeTest` for each architecture. The hidden
`--smoke-test` mode checks real controls for initially empty text, synthetic
Unicode WM_CHAR input (including surrogate pairs), multiline Enter, and clearing.
It never shows or focuses the window and does not activate or switch the IME.
Passing it is not evidence that actual QiQiIME composition or candidate UI
works; those checks require the normal visible host and manual observation.
