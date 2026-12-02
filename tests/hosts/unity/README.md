# QiQiIME Unity UILess host

This is a minimal Unity 2022.3+ Windows x64 project for testing QiQiIME's
host-rendered candidate UI in a game-style overlay. The engine draws the
candidate list; the native bridge returns `FALSE` from
`ITfUIElementSink::BeginUIElement`.

## Prepare

1. Install/register the x64 QiQiIME build for the current machine.
2. From the repository root, build and deploy the native bridge:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tests\hosts\uiless\Build.ps1
   ```

3. Open `tests\hosts\unity` with Unity 2022.3 LTS or newer.
4. Open and Play `Assets/Scenes/QiQiUiless.unity`.

The host loads `Assets/Plugins/Windows/x86_64/QiQiUilessBridge.dll`. The DLL and
its generated `.meta` file are intentionally ignored by Git and must not be
copied from another machine/architecture.

## Test

1. Select QiQi Wubi 86 with `Win+Space`.
2. Click **Initialize TSF host**.
3. Type `wqiy`, `bbbb`, or a code from the test dictionary.
4. Check that:
   - Unity renders the candidate buttons inside the game overlay;
   - QiQiIME's native popup never appears;
   - Space/Enter/number keys, candidate buttons, paging keys and Escape update
     the TSF context; and
   - the displayed HRESULT remains successful.
5. Test focus loss, shutdown, windowed mode, borderless fullscreen and exclusive
   fullscreen where the selected Unity version supports them.

The current host deliberately consumes TSF keyboard events through the test
bridge. It is not evidence that a separate Unity Input System field has native
TSF support. Record that distinction when adding real-host results.
