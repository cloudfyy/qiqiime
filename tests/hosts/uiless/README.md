# QiQiIME game UILess bridge

`QiQiUilessBridge.dll` is the shared native bridge used by the Unity and Unreal
test hosts in this directory. It is a Windows x64 test fixture, not production
engine middleware.

The bridge:

- activates `ITfThreadMgr2` with
  `TF_TMAE_UIELEMENTENABLEDONLY`;
- creates a private TSF document/context and lets Windows activate the currently
  selected input profile;
- receives `ITfUIElementSink` Begin/Update/End callbacks;
- exposes candidate strings, page/selection state, composition text and context
  text through a small C ABI; and
- provides candidate selection, abort and key routing back to the text service.

Candidate rendering is intentionally done by Unity or Unreal. The native bridge
returns the host-required `FALSE` from `BeginUIElement`, so QiQiIME must not show
its own candidate popup. Any unrelated UI element or TSF error is returned through
the real HRESULT; the host does not claim success after a failed UI refresh.

## Build and install

QiQiIME must already be installed or registered and selected as the active input
profile.
Then, from the repository root:

```powershell
powershell -ExecutionPolicy Bypass -File tests\hosts\uiless\Build.ps1
```

The script builds `build\hosts\uiless\x64\Release\QiQiUilessBridge.dll`, then
copies the DLL to the Unity plug-in directory and copies the DLL/import library
to the Unreal third-party directory. It also runs a C API smoke test that verifies
the DLL can load and returns the real `ERROR_NOT_READY` HRESULT before
initialization. Generated copies are ignored by Git.

The bridge owns one STA TSF session. Unity/Unreal code must initialize, send key
events and shut it down on the same game-thread identity. Initialization returns
the actual COM/TSF HRESULT when another COM apartment mode or an invalid engine
window prevents TSF activation.

## Manual acceptance

1. Select QiQi Wubi 86 with `Win+Space`.
2. Focus the running Unity or Unreal host and enable the input overlay.
3. Type `wqiy`, `bbbb` or another dictionary code.
4. Verify:
   - candidates are rendered by the engine host;
   - the native QiQi candidate popup is absent;
   - selection and paging work through the engine-rendered list;
   - Enter/Space/number selection updates the TSF context; and
   - Escape, focus loss and application exit end the candidate UI cleanly.
5. Repeat in windowed, borderless fullscreen and exclusive-fullscreen modes when
   the engine version supports them.

This host routes keys through the real per-thread TSF keystroke manager and uses
the active Windows input profile. It does not prove every game engine's native
text-field implementation automatically supplies TSF key delivery. That
distinction remains an explicit compatibility result in `docs/hosts.md`.
