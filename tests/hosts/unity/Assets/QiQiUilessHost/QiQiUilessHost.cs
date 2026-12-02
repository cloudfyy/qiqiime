// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

using System;
using System.Runtime.InteropServices;
using System.Text;
using UnityEngine;

namespace QiQiIme.UnityHost
{
    public sealed class QiQiUilessHost : MonoBehaviour
    {
        [StructLayout(LayoutKind.Sequential)]
        private struct NativeState
        {
            public uint StructSize;
            public uint Revision;
            public int LastHResult;
            public int LastUiHResult;
            public uint Active;
            public uint Focused;
            public uint CandidateVisible;
            public uint CandidateCount;
            public uint PageCount;
            public uint CurrentPage;
            public uint CurrentPageStart;
            public uint CurrentPageEnd;
            public uint SelectedIndex;
            public uint BeginCount;
            public uint UpdateCount;
            public uint EndCount;
            public uint TextLength;
            public uint CompositionLength;
        }

        private static class Native
        {
            private const string LibraryName = "QiQiUilessBridge";

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessInitialize(IntPtr hostWindow);

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessShutdown();

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern uint QiQiUilessGetLastStage();

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessSetFocus(uint focused);

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessProcessKeyDown(
                uint virtualKey,
                uint keyData,
                out int eaten);

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessProcessKeyUp(
                uint virtualKey,
                uint keyData,
                out int eaten);

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessSelectCandidate(uint index);

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessAbortCandidate();

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessClearText();

            [DllImport(LibraryName, CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
            public static extern int QiQiUilessGetState(ref NativeState state);

            [DllImport(
                LibraryName,
                CallingConvention = CallingConvention.Cdecl,
                CharSet = CharSet.Unicode,
                ExactSpelling = true)]
            public static extern int QiQiUilessGetCandidate(
                uint index,
                StringBuilder buffer,
                uint capacity,
                out uint required);

            [DllImport(
                LibraryName,
                CallingConvention = CallingConvention.Cdecl,
                CharSet = CharSet.Unicode,
                ExactSpelling = true)]
            public static extern int QiQiUilessGetText(
                StringBuilder buffer,
                uint capacity,
                out uint required);

            [DllImport(
                LibraryName,
                CallingConvention = CallingConvention.Cdecl,
                CharSet = CharSet.Unicode,
                ExactSpelling = true)]
            public static extern int QiQiUilessGetComposition(
                StringBuilder buffer,
                uint capacity,
                out uint required);
        }

        private const int HresultInsufficientBuffer = unchecked((int)0x8007007A);
        private bool initialized;
        private bool dllFault;
        private int lastResult;
        private uint lastStage;
        private string status = "Bridge not initialized.";
        private string contextText = string.Empty;
        private string composition = string.Empty;
        private string[] candidates = Array.Empty<string>();
        private NativeState state;

        private void OnDestroy()
        {
            if (!initialized)
            {
                return;
            }

            try
            {
                lastResult = Native.QiQiUilessShutdown();
            }
            catch (DllNotFoundException)
            {
                lastResult = -2147024770;
            }

            initialized = false;
        }

        private void OnApplicationFocus(bool hasFocus)
        {
            if (!initialized || dllFault)
            {
                return;
            }

            try
            {
                lastResult = Native.QiQiUilessSetFocus(hasFocus ? 1u : 0u);
            }
            catch (DllNotFoundException exception)
            {
                RecordDllFault(exception);
            }
        }

        private void OnGUI()
        {
            const float margin = 24f;
            var area = new Rect(
                margin,
                margin,
                Mathf.Max(320f, Mathf.Min(960f, Screen.width - margin * 2f)),
                Mathf.Max(420f, Mathf.Min(680f, Screen.height - margin * 2f)));
            GUILayout.BeginArea(area, GUI.skin.box);
            GUILayout.Label("QiQiIME Unity UILess host", HeaderStyle);
            GUILayout.Label(
                "Select QiQi Wubi 86, initialize the bridge, then type Wubi codes. " +
                "The list below is rendered by Unity; QiQiIME's native candidate popup must remain hidden.",
                BodyStyle);
            GUILayout.Space(8f);

            if (GUILayout.Button(initialized ? "Restart TSF host" : "Initialize TSF host", ButtonStyle))
            {
                RestartBridge();
            }

            if (initialized)
            {
                GUILayout.BeginHorizontal();
                if (GUILayout.Button("Clear text", ButtonStyle))
                {
                    InvokeNative(Native.QiQiUilessClearText, "clear text");
                }

                if (GUILayout.Button("Abort candidate", ButtonStyle))
                {
                    InvokeNative(Native.QiQiUilessAbortCandidate, "abort candidate");
                }
                GUILayout.EndHorizontal();

                ProcessNativeKeyEvent();
                RefreshNativeState();

                GUILayout.Space(8f);
                GUILayout.Label("Context text: " + contextText, BodyStyle);
                GUILayout.Label("Composition: " + composition, BodyStyle);
                GUILayout.Label(
                    "Page: " + DisplayPage() +
                    "  Selection: " + DisplaySelection() +
                    "  Begin/Update/End: " +
                    state.BeginCount + "/" + state.UpdateCount + "/" + state.EndCount,
                    BodyStyle);
                GUILayout.Space(6f);

                if (state.CandidateVisible != 0)
                {
                    DrawCandidates();
                }
                else
                {
                    GUILayout.Label("No active UILess candidate list.", MutedStyle);
                }
            }

            GUILayout.FlexibleSpace();
            GUILayout.Label("Status: " + status, dllFault ? ErrorStyle : BodyStyle);
            GUILayout.Label(
                "Last HRESULT: " + FormatHResult(lastResult) +
                "  UI HRESULT: " + FormatHResult(state.LastUiHResult) +
                "  Stage: " + lastStage,
                BodyStyle);
            GUILayout.EndArea();
        }

        private void RestartBridge()
        {
            try
            {
                if (initialized)
                {
                    lastResult = Native.QiQiUilessShutdown();
                }

                state = default;
                contextText = string.Empty;
                composition = string.Empty;
                candidates = Array.Empty<string>();
                lastResult = Native.QiQiUilessInitialize(IntPtr.Zero);
                lastStage = Native.QiQiUilessGetLastStage();
                initialized = lastResult >= 0;
                dllFault = false;
                status = initialized
                    ? "TSF UILess session is active."
                    : "TSF initialization failed; inspect the HRESULT.";
            }
            catch (DllNotFoundException exception)
            {
                RecordDllFault(exception);
            }
            catch (EntryPointNotFoundException exception)
            {
                RecordDllFault(exception);
            }
            catch (BadImageFormatException exception)
            {
                RecordDllFault(exception);
            }
        }

        private void ProcessNativeKeyEvent()
        {
            var current = Event.current;
            if (current == null ||
                (current.type != EventType.KeyDown && current.type != EventType.KeyUp) ||
                !TryVirtualKey(current.keyCode, out uint virtualKey))
            {
                return;
            }

            uint keyData = current.type == EventType.KeyDown ? 1u : 0xC0000001u;
            int eaten = 0;
            int result;
            if (current.type == EventType.KeyDown)
            {
                result = Native.QiQiUilessProcessKeyDown(virtualKey, keyData, out eaten);
            }
            else
            {
                result = Native.QiQiUilessProcessKeyUp(virtualKey, keyData, out eaten);
            }

            lastResult = result;
            status = eaten != 0 ? "QiQiIME consumed the key." : "The engine may handle this key.";
            if (eaten != 0)
            {
                current.Use();
            }
        }

        private static bool TryVirtualKey(KeyCode code, out uint virtualKey)
        {
            if (code >= KeyCode.A && code <= KeyCode.Z)
            {
                virtualKey = (uint)('A' + (code - KeyCode.A));
                return true;
            }

            if (code >= KeyCode.Alpha0 && code <= KeyCode.Alpha9)
            {
                virtualKey = (uint)('0' + (code - KeyCode.Alpha0));
                return true;
            }

            if (code >= KeyCode.Keypad0 && code <= KeyCode.Keypad9)
            {
                virtualKey = 0x60u + (uint)(code - KeyCode.Keypad0);
                return true;
            }

            virtualKey = code switch
            {
                KeyCode.Return or KeyCode.KeypadEnter => 0x0Du,
                KeyCode.Backspace => 0x08u,
                KeyCode.Escape => 0x1Bu,
                KeyCode.Space => 0x20u,
                KeyCode.LeftArrow => 0x25u,
                KeyCode.UpArrow => 0x26u,
                KeyCode.RightArrow => 0x27u,
                KeyCode.DownArrow => 0x28u,
                KeyCode.PageUp => 0x21u,
                KeyCode.PageDown => 0x22u,
                KeyCode.LeftShift or KeyCode.RightShift => 0x10u,
                KeyCode.LeftControl or KeyCode.RightControl => 0x11u,
                KeyCode.LeftAlt or KeyCode.RightAlt => 0x12u,
                KeyCode.CapsLock => 0x14u,
                KeyCode.Minus => 0xBDu,
                KeyCode.Equals or KeyCode.KeypadEquals => 0xBBu,
                KeyCode.LeftBracket => 0xDBu,
                KeyCode.RightBracket => 0xDDu,
                KeyCode.Semicolon => 0xBAu,
                KeyCode.Quote => 0xDEu,
                _ => 0u
            };
            return virtualKey != 0;
        }

        private void RefreshNativeState()
        {
            state.StructSize = checked((uint)Marshal.SizeOf<NativeState>());
            lastResult = Native.QiQiUilessGetState(ref state);
            if (lastResult < 0)
            {
                status = "State refresh failed.";
                return;
            }

            contextText = ReadText((buffer, capacity, out required) =>
                Native.QiQiUilessGetText(buffer, capacity, out required));
            composition = ReadText((buffer, capacity, out required) =>
                Native.QiQiUilessGetComposition(buffer, capacity, out required));

            var nextCandidates = new string[state.CandidateCount];
            for (uint index = 0; index < state.CandidateCount; ++index)
            {
                nextCandidates[index] = ReadCandidate(index);
            }
            candidates = nextCandidates;
        }

        private void DrawCandidates()
        {
            int start = checked((int)state.CurrentPageStart);
            int end = checked((int)Math.Min(
                state.CurrentPageEnd,
                (uint)candidates.LongLength));
            GUILayout.BeginHorizontal();
            for (int index = start; index < end; ++index)
            {
                var ordinal = index - start + 1;
                bool selected = state.SelectedIndex == (uint)index;
                var label = (selected ? "> " : string.Empty) + ordinal + ". " + candidates[index];
                if (GUILayout.Button(label, CandidateStyle, GUILayout.Height(42f)))
                {
                    lastResult = Native.QiQiUilessSelectCandidate((uint)index);
                }
            }
            GUILayout.EndHorizontal();
        }

        private string DisplayPage()
        {
            return state.PageCount == 0
                ? "0/0"
                : (state.CurrentPage + 1) + "/" + state.PageCount;
        }

        private string DisplaySelection()
        {
            return state.SelectedIndex == uint.MaxValue
                ? "none"
                : state.SelectedIndex.ToString();
        }

        private delegate int ReadStringCall(
            StringBuilder buffer,
            uint capacity,
            out uint required);

        private string ReadText(ReadStringCall call)
        {
            uint required;
            var buffer = new StringBuilder(1024);
            int result = call(buffer, (uint)buffer.Capacity, out required);
            if (result == HresultInsufficientBuffer ||
                required > buffer.Capacity)
            {
                buffer = new StringBuilder(checked((int)required));
                result = call(buffer, required, out required);
            }
            lastResult = result;
            if (result < 0)
            {
                status = "Text read failed.";
                return string.Empty;
            }
            return buffer.ToString();
        }

        private string ReadCandidate(uint index)
        {
            uint required;
            var buffer = new StringBuilder(128);
            int result = Native.QiQiUilessGetCandidate(
                index,
                buffer,
                (uint)buffer.Capacity,
                out required);
            if (result == HresultInsufficientBuffer ||
                required > buffer.Capacity)
            {
                buffer = new StringBuilder(checked((int)required));
                result = Native.QiQiUilessGetCandidate(
                    index,
                    buffer,
                    required,
                    out required);
            }
            lastResult = result;
            if (result < 0)
            {
                status = "Candidate read failed.";
                return string.Empty;
            }
            return buffer.ToString();
        }

        private void InvokeNative(Func<int> call, string operation)
        {
            try
            {
                lastResult = call();
                status = lastResult >= 0
                    ? operation + " succeeded."
                    : operation + " failed.";
            }
            catch (DllNotFoundException exception)
            {
                RecordDllFault(exception);
            }
            catch (EntryPointNotFoundException exception)
            {
                RecordDllFault(exception);
            }
            catch (BadImageFormatException exception)
            {
                RecordDllFault(exception);
            }
        }

        private void RecordDllFault(Exception exception)
        {
            initialized = false;
            dllFault = true;
            lastResult = exception.HResult;
            lastStage = 0;
            status = exception.GetType().Name + ": " + exception.Message;
        }

        private static string FormatHResult(int value)
        {
            return "0x" + unchecked((uint)value).ToString("X8");
        }

        private static GUIStyle HeaderStyle => new(GUI.skin.label)
        {
            fontSize = 26,
            fontStyle = FontStyle.Bold,
            normal = { textColor = Color.white }
        };

        private static GUIStyle BodyStyle => new(GUI.skin.label)
        {
            fontSize = 17,
            wordWrap = true,
            normal = { textColor = new Color(0.88f, 0.92f, 0.95f) }
        };

        private static GUIStyle MutedStyle => new(GUI.skin.label)
        {
            fontSize = 16,
            normal = { textColor = new Color(0.7f, 0.75f, 0.78f) }
        };

        private static GUIStyle ErrorStyle => new(GUI.skin.label)
        {
            fontSize = 17,
            wordWrap = true,
            normal = { textColor = new Color(1f, 0.55f, 0.55f) }
        };

        private static GUIStyle ButtonStyle => new(GUI.skin.button)
        {
            fontSize = 18,
            fixedHeight = 42f
        };

        private static GUIStyle CandidateStyle => new(GUI.skin.button)
        {
            fontSize = 18,
            wordWrap = false
        };
    }

    public static class QiQiUilessBootstrap
    {
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.BeforeSceneLoad)]
        private static void CreateHost()
        {
            if (UnityEngine.Object.FindFirstObjectByType<QiQiUilessHost>() != null)
            {
                return;
            }

            var host = new GameObject("QiQiIME UILess Host");
            UnityEngine.Object.DontDestroyOnLoad(host);
            host.AddComponent<QiQiUilessHost>();
        }
    }
}
