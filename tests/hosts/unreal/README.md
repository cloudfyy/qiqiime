# QiQiIME Unreal UILess host

This Unreal Engine 5.5 C++ project tests QiQiIME's host-rendered candidate UI.
It uses the same native TSF bridge as the Unity host, but renders the
composition and candidate list from `AHUD::DrawHUD` in the Unreal game loop.

## Prepare

1. Install/register the x64 QiQiIME build.
2. Build and deploy the bridge from the repository root:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tests\hosts\uiless\Build.ps1
   ```

3. Open `tests\hosts\unreal\QiQiUilessGame.uproject` in Unreal Engine 5.5.
4. Generate project files if required and launch the project as a standalone
   Windows game.

The Unreal build rule fails with an explicit instruction if
`ThirdParty\QiQiUiless\Win64\QiQiUilessBridge.lib` or the DLL is missing. These
generated files are ignored by Git; do not copy them between machines.

## Controls

- `Win+Space`: select QiQi Wubi 86.
- Letters and digits: forward the key to the shared TSF session.
- Space/Enter, arrows, PageUp/PageDown, Backspace and Escape: exercise normal
  candidate/input operations.
- `F1`: refocus the TSF document.
- `F5`: clear the test context.
- `F6`: abort the active candidate list.

## Acceptance

Check that Unreal draws all candidates, the QiQi native candidate popup remains
hidden, the candidate selection/page counters change, and the TSF text updates
after Space/Enter/digit selection. Repeat the host in windowed, borderless and
exclusive-fullscreen modes where the installed engine/RHI supports them.

This project routes keys through the real Windows TSF keystroke manager and uses
the currently selected input profile. Passing it does not prove an arbitrary Unreal
`SEditableText` implementation automatically supplies TSF input; record that as
a separate engine integration result.
