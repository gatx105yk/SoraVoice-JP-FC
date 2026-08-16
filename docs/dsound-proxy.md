# The DSOUND proxy exported 1 of 12 functions

**This affects upstream SoraVoice, not just the Japanese fork.** If you use
SoraVoice and record your play, you have probably hit it.

## Symptom

MSI Afterburner (with RivaTuner Statistics Server) cannot start a capture.
The on-screen display works. The framerate limiter works. Only recording fails,
and it fails **silently** — no error, the capture just never starts.

Remove `DSOUND.dll` from the game folder and recording works again. Removing
only `voice\ed_voice.dll` does not help; the proxy alone is enough to break it.

The mod does not touch rendering at all — `grep` for `d3d`, `Present`, `WndProc`
returns nothing — so the graphics path was never a plausible culprit.

## Cause

SoraVoice loads itself by shipping a `DSOUND.dll` next to the game that
forwards to the real one. That proxy exported exactly one function:

```
DirectSoundCreate   @1
```

The real `System32\dsound.dll` exports **twelve**:

| ord | name |
|---|---|
| 1 | DirectSoundCreate |
| 2 | DirectSoundEnumerateA |
| 3 | DirectSoundEnumerateW |
| 4 | DllCanUnloadNow |
| 5 | DllGetClassObject |
| 6 | **DirectSoundCaptureCreate** |
| 7 | **DirectSoundCaptureEnumerateA** |
| 8 | **DirectSoundCaptureEnumerateW** |
| 9 | GetDeviceID |
| 10 | DirectSoundFullDuplexCreate |
| 11 | DirectSoundCreate8 |
| 12 | **DirectSoundCaptureCreate8** |

RTSSHooks.dll runs **inside the game process**. When Afterburner's audio capture
asks that process for `DirectSoundCaptureCreate`, the loader searches the
application directory before `System32`, finds the proxy, and finds no such
export. Capture gives up.

The OSD and the framerate limiter never call into dsound, which is exactly why
they kept working — the symptom pattern matches the cause precisely.

## Fix

Export all twelve with **ordinals identical to the real DLL**, and forward the
eleven we do not hook.

Ordinals matter: `ED6_WIN.exe` imports `DirectSoundCreate` **by ordinal `#1`**,
so `@1` cannot move.

```
LIBRARY "dsound.dll"
EXPORTS
DirectSoundCreate            = Hooked_DirectSoundCreate            @1
DirectSoundEnumerateA        = Fwd_DirectSoundEnumerateA           @2
DirectSoundEnumerateW        = Fwd_DirectSoundEnumerateW           @3
DllCanUnloadNow              = Fwd_DllCanUnloadNow                 @4
DllGetClassObject            = Fwd_DllGetClassObject               @5
DirectSoundCaptureCreate     = Fwd_DirectSoundCaptureCreate        @6
DirectSoundCaptureEnumerateA = Fwd_DirectSoundCaptureEnumerateA    @7
DirectSoundCaptureEnumerateW = Fwd_DirectSoundCaptureEnumerateW    @8
GetDeviceID                  = Fwd_GetDeviceID                     @9
DirectSoundFullDuplexCreate  = Fwd_DirectSoundFullDuplexCreate     @10
DirectSoundCreate8           = Fwd_DirectSoundCreate8              @11
DirectSoundCaptureCreate8    = Fwd_DirectSoundCaptureCreate8       @12
```

The forwarders are thin: every one is `__stdcall` returning `HRESULT`, so only
the argument count has to be right for the stack to stay balanced. Parameters
are left untyped so the DirectX SDK is not needed to build.

`DllCanUnloadNow` returns `S_FALSE` if the real DLL is unreachable — "keep me
loaded" is the safe answer when the game still imports from us.

`DirectSoundCreate` and the `SetGameDSound` path used for BGM handling are
unchanged, so voice and BGM behaviour is identical.

Verified with `dumpbin /exports`: twelve entries, names and ordinals matching
the system DLL.

## Unrelated but worth knowing: capture timing

After capture started working, recordings came out with drifting audio and a
fast-forward look. The cause was not the mod:

```
avih frame count : 1456
strh frame count : 3357     <- inconsistent
actual audio     : 24.1 s
```

The game was running far above 60 fps (roughly 139) because the framerate limit
had been turned off, while Afterburner wrote "60 fps" into the header. The
player then reads a 56-second video against 24 seconds of audio.

**Cap the game itself at 60 fps** (`FpsMode` / `WaitVSync` in the game's
config), rather than limiting on the recorder side or leaving it uncapped.
