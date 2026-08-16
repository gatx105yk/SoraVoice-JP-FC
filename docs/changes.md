# Changes from upstream SoraVoice (Lite)

Required by GPLv3 §5(a) — a list of what was modified.

Upstream: <https://github.com/ZhenjianYang/SoraVoice>

---

## New files

| file | purpose |
|---|---|
| `ed_voice/core/voice_table.{h,cpp}` | Loads `voice_table.bin`; looks up a voice by (script, message bytes, occurrence). |
| `ed_voice/core/talk_hook.{h,cpp}` | Hooks the VM's three talk opcodes so scripts that carry no tags can still play voices. |
| `ed_voice/player/decoder_downmix.h` | Presents any decoder as a fixed channel count so the persistent output device never has to reopen. |

## Modified

### `hooked_dll/hooked_dll.cpp`, `def/Hooked_dsound.def`

Export all twelve dsound functions instead of one; forward the eleven that are
not hooked, with ordinals matching the system DLL. Fixes silent failure of
in-process audio capture (MSI Afterburner / RTSS). See
[`dsound-proxy.md`](dsound-proxy.md). `DirectSoundCreate` and `SetGameDSound`
are unchanged.

### `ed_voice/player/sound_buffer.cpp`

- waveOut backend now opens **one persistent device** at startup and keeps it
  alive with looping silence, instead of opening and closing per voice. A reopen
  renegotiates an HDMI link and drops the BGM on XP.
- `SetVolume` on the device is a no-op. `waveOutSetVolume` moves the whole wave
  output on a device without `WAVECAPS_VOLUME`, and on XP the game's BGM shares
  that path — setting the voice to 30% took the BGM with it.
- Buffers use `IDirectSoundBuffer` (v1) rather than querying for
  `IDirectSoundBuffer8`. Buffers created by the game's v1 device do not support
  the v8 interface, and the failed QI was silently killing voice playback when
  sharing the game's device.
- Dropped `DSBCAPS_GETCURRENTPOSITION2`.

### `ed_voice/player/player.cpp`

- Voice volume is applied in software to the decoded PCM.
- The persistent device is pre-warmed on the worker thread at **48000 Hz /
  stereo / 16-bit**, and every voice is upmixed to match. Opening it in mono —
  which all voice files are — pulled the game's BGM down to mono with it on XP.

### `ed_voice/utils/create_dsound.cpp`

- Optional BGM monitor (off by default) that hooks the game's
  `CreateSoundBuffer` to measure real stalls rather than guess at them.
- Keep-alive silent buffer with `DSBCAPS_GLOBALFOCUS`.

### `ed_voice/core/sora_voice.cpp`

- Page queue so messages that span pages play one voice per page, released by
  the dialogue-advance hook.
- Entry point for the talk hook.

### `ed_voice/bridge/bridge_dat.cpp`

- Removed the "current scenario" bookkeeping. It could not work: the game loads
  further scripts right after a map loads, so the value is overwritten before it
  is used. The talk hook reads the script's own name out of the loaded buffer
  instead.

---

## Data not included

`voice_table.bin` is generated from the game's own scripts and voice files and
is **not** distributed here, for the same reason the voice files are not.
