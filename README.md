# SoraVoice for the Japanese PC release of *Trails in the Sky FC*
### 日本語 PC 版『英雄伝説 空の軌跡 FC』ボイス MOD（導入キット）

## 日本語

日本語 PC 版『英雄伝説 空の軌跡 FC』（`ED6_WIN.exe`、ファルコム公式アップデート **1.0.4.7** 適用後）で、
Evolution 版の音声を鳴らすための**導入キット**です。ZhenjianYang 氏の
[SoraVoice (Lite)](https://github.com/ZhenjianYang/SoraVoice) を土台にしています。

**導入（3 ステップ・Python 不要）**

1. [`release/SoraVoice-JP-FC_kit.zip`](release/SoraVoice-JP-FC_kit.zip) を落として展開する
2. ご自身で用意した音声（`ch*.ogg`）を、キットの `voice\ogg` に入れる
3. `インストール.bat` をダブルクリックし、ゲームフォルダ（`ED6_WIN.exe` がある場所）を指定する

`[OK]` が並べば完了です。詳しい手順・既知の事項は [`kit/README_ja.md`](kit/README_ja.md) にあります。

**お読みください**

- キットは**ファイルを足すだけで、ゲームの exe には一切触りません**。やめたくなったら `DSOUND.dll` と
  `voice` フォルダを消すだけで元に戻ります
- **音声ファイル・シナリオ・ゲーム本体は含みません**（すべて日本ファルコムの著作物です）。
  音声はご自身でご用意ください。入手方法はここでは扱いません
- 通信は行いません。書き出すのはゲームフォルダ内の `voice\ed_voice.log` だけです。
  配布物に作者の個人情報は含めていません
- **一回限りの公開です。追加のアップデートやサポートの予定はありません。**
  不具合の報告は読みますが、対応はお約束できません
- 解析・プログラム・検証ツール・文書は Anthropic の **Claude（Claude Code）**と一緒に作りました。
  書いてあることは実機・実バイト・第三者の配置と突き合わせて確かめていますが、
  見ず知らずの人のパッチと同じ目で読んでください
- 謝辞は [`CREDITS.md`](CREDITS.md) に。先人が公開してくれたコードとデータが無ければ、
  日本語版で声を鳴らすことはできませんでした

> **これは何ではないか** — 本キットは**日本語ディスク版**（Falcom の PC 版）に音声を足すものです。
> 英語版（XSEED / Steam / GOG）に日本語テキストを戻すいわゆる "JP script" パッチとは別物で、
> 英語版には使えません。

技術的な話（64KB 超えの scena をどう鳴らしたか、DSOUND プロキシのエクスポート修正、検証の方法）は
以下の英語部分と [`docs/`](docs) にあります。

---

## English

*(Japanese readers: see the section above.)*

Voice-acting patch for the **Japanese PC edition** of
*英雄伝説 空の軌跡 FC* (`ED6_WIN.exe`), built on
[SoraVoice (Lite)](https://github.com/ZhenjianYang/SoraVoice) by ZhenjianYang.

The upstream project targets the Chinese and English releases. This fork adds
what the Japanese release needs, and fixes a few problems that turned out to
affect every platform.

**No game data is distributed here.** Voice files, scripts and executables all
belong to Nihon Falcom. This repository contains source code and documentation
only.

**What this is not.** This targets the **Japanese PC release** (Falcom's own disc
edition). It is unrelated to the "JP script" patches that restore Japanese text on
the Western (XSEED / Steam / GOG) release, and it does not work with those builds.

### What you have to supply yourself

| | Where it comes from |
|---|---|
| The game | 『英雄伝説 空の軌跡 FC』 (Japanese PC release), plus Falcom's official **1.0.4.7** update |
| Voice files | 31,369 `.ogg` extracted from your own copy of *Trails in the Sky the 3rd Evolution* |
| Voice scripts | see below |

**Voice scripts.** The voiced scenario files (`._SN` with `#NNNNNv` tags) are
Falcom's text with markers inserted, so they are not published here or anywhere
else. What *is* public is the material they were derived from:

- [**ZhenjianYang/SoraVoiceScripts**](https://github.com/ZhenjianYang/SoraVoiceScripts)
  — the voice-ID assignments. `cn.fc/out.msg` pairs each line of the Evolution
  script with the voice that speaks it; that mapping is what the Japanese
  placement was built from and checked against. The
  [20180815 release](https://github.com/ZhenjianYang/SoraVoiceScripts/releases/tag/20180815)
  also ships finished tagged scripts, but only for the Chinese and English
  releases — **there is no Japanese set**.
- [**ZhenjianYang/EDDecompiler**](https://github.com/ZhenjianYang/EDDecompiler)
  — the scenario decompiler/recompiler used to insert the tags.
- [**ZhenjianYang/SoraVoice**](https://github.com/ZhenjianYang/SoraVoice)
  — upstream, and the source of `ed6501.ogg` and the extlibs listed under
  *Building*.

So this repository on its own will not give you a playable mod. It gives you
the code, and enough of a record to rebuild the data side yourself.

The audio code is shared with the SC port, which lives in its own repository
and has had considerably more play-testing. If you are choosing where to start,
start there.

---

## What this adds over upstream

### 1. Voices in maps whose script exceeds 64 KB

ED6 stores every offset inside a `._SN` scenario file as a **16-bit value**, so
a script must stay under 65,535 bytes. Inserting voice tags pushes some scripts
past that limit, and the game crashes the moment you enter one of those maps.

Rather than dropping those maps' voices, the mapping is moved outside the file:
`voice_table.bin` keys on **the raw bytes of each message plus its occurrence
index**, and a hook on the VM's three talk opcodes plays the voice when the game
displays that message.

In FC, keeping the displayed text at the original wording brought most of the
affected scripts back under the limit, so only one still needs the external
table. The install kit writes only the scripts that actually carry tags; anything
it does not write is read by the game from its own archive, exactly as shipped —
see [`docs/development-log.md`](docs/development-log.md) for why that matters.

See [`docs/oversized-scena.md`](docs/oversized-scena.md).

### 2. DSOUND proxy exported only 1 of 12 functions

**This one affects upstream too, and is worth reading even if you do not care
about the Japanese release.**

The `DSOUND.dll` proxy exported `DirectSoundCreate` and nothing else. Anything
else in the process that reaches for `dsound.dll` gets the proxy instead of the
real DLL, because the application directory is searched first — and that
includes code injected into the game, such as `RTSSHooks.dll` doing MSI
Afterburner's audio capture. Those callers ask for `DirectSoundCaptureCreate`,
find no such export, and give up.

The visible symptom: **video capture silently fails while the OSD and the
framerate limiter keep working** (neither of those touches dsound).

Fixed by exporting all twelve functions with ordinals matching the real
`System32\dsound.dll` and forwarding the eleven we do not hook.
`DirectSoundCreate` behaviour is unchanged.

See [`docs/dsound-proxy.md`](docs/dsound-proxy.md).

### 3. Audio fixes

- **BGM dropouts on XP + HDMI** — voice playback opened and closed a waveOut
  device per line; on NVIDIA HDMI each reopen renegotiates the link and the BGM
  goes silent for a moment. Now one device is opened at startup and kept alive
  with looping silence.
- **Mono output** — that persistent device was opened at 1ch because every
  voice file is mono. On XP the game's DirectSound BGM is mixed through the same
  wave path, so it was dragged down to mono with it. The device now opens in
  stereo and mono voices are duplicated into both channels.
- Voice volume is applied **in software to the decoded PCM**, never via
  `waveOutSetVolume` — on a device without per-stream volume that moves the
  whole wave output, which took the BGM down with the voice.

### 4. Install kit

Installation is a small kit (`インストール.bat` + `tools/svkit.exe`) that only
**adds** files: it extracts each original scenario from the user's own `.dat`
archive, applies a binary diff, verifies the SHA-256, and writes the result to
`voice/scena/`. It never modifies the game executable, and it refuses any file
whose original does not match the expected version. Voice files are supplied by
the user; the kit only checks that they are present.

---

## Status

| | |
|---|---|
| Voice lines playing | 32,494 (28,206 distinct voices) |
| Scripts carrying tags | 401, none over 64 KB |
| Handled by the external table | 1 script, 784 lines |
| Install kit (bat + svkit) | tested end to end; result hash-identical to the reference install |
| Real hardware (Windows XP) | install verified; **no full playthrough** |
| Automated checks | passing |

**FC has not been played through with the mod attached.** The install kit has
been verified end to end (its output is hash-identical to the reference install),
and the offline checks pass, but nobody has sat down and played it. Reports
welcome — especially crashes.

### What it was tested against

The game used throughout was the Japanese retail release
**『英雄伝説 空の軌跡 FC＆SC 完全版』** (Falcom, DVD-ROM), with the official
Falcom updates applied — **1.0.4.7** for FC and **1.0.2.1** for SC. The kit
checks every scenario it touches against the expected original and skips
anything else; the executable is left exactly as Falcom shipped it (the game
still asks for its disc as it normally does).

Voice files come from *Trails in the Sky the 3rd Evolution* and are not
distributed here.

**Test machine (Windows XP SP3, 32-bit)**

| | |
|---|---|
| Board | BIOSTAR H61MHV3 |
| Audio | Realtek ALC897 (onboard, analog out) |
| GPU | NVIDIA GTX 960, driver 368.81 (last XP-capable branch) |
| Capture | MSI Afterburner 4.6.5 + RivaTuner Statistics Server 7.3.4 |

Development and offline verification were done on Windows 11; only the runtime
behaviour was checked on XP.

A few environment quirks surfaced during testing that turned out **not** to be
caused by this mod — they reproduce on an unmodified install:

- Some short sound effects (title-screen cursor, for instance) do not play
  through **HDMI** audio in SC. FC is unaffected. Analog output is fine.
- Reverb-like echo on voices traced to the Realtek driver's environment effect,
  not to the audio path. Turning the effect off resolves it.

If you hit something odd, checking it against an unmodified install first will
usually save time.

### On the use of AI

Most of this fork — the analysis, the code, the verification tooling and this
documentation — was produced by working with **Claude (Anthropic)** over a long
series of sessions. That includes the 64 KB investigation, the external voice
table, the dsound export fix and the install kit.

Every behavioural claim above was checked against something independent of the
model: bytes dumped from the running game, `dumpbin` output, the Chinese
release's own voice-ID assignments, the Evolution script cross-checked against
the original line by line, and running the install kit on real hardware. **What
was not done is a playthrough** — see the table above.

Several confident-sounding conclusions were wrong on the first pass and only
came apart under those checks. One of them was reported as a hard limit —
"4,695 lines cannot be voiced" — and turned out to be four bugs in the checking
tool. So please treat the code as you would any other patch from a stranger —
read it, and report what breaks.

---

## Building

Requires Visual Studio 2022 Build Tools (x86).

**This repository holds only the code.** The upstream project's third-party
libraries are not vendored here, so you have to place them yourself before the
DLL will link. The project files expect this layout:

```
<repo>/
  src/                     (here)
  solution/                (here)
  build/                   (here)
  extlibs/                 ← you supply
    include/
    ogg/include/
    vorbis/include/
    lib/<Configuration>/   libavcodec.a libavformat.a libavutil.a libswresample.a
    googletest/            only needed for the test projects
  YY-Thunks-Objs/          ← you supply, only for Windows XP support
    objs/x86/YY_Thunks_for_WinXP.obj
  bin/                     ← build output lands here
```

- Ogg/Vorbis and FFmpeg come from
  [SoraVoice](https://github.com/ZhenjianYang/SoraVoice) upstream — the decoder
  sources (`src/ed_voice/player/decoder_ogg.cpp`, `decoder_ffmpeg.cpp`) include
  `vorbis/vorbisfile.h` and `libavcodec/avcodec.h`.
- [YY-Thunks](https://github.com/Chuyu-Team/YY-Thunks) is only needed if you
  want the binary to run on Windows XP.

Then:

```
build\build_edvoice_fork.bat Rls_Log   ed_voice.dll
build\build_dsound_fork.bat            DSOUND.dll (proxy)
```

`ed_voice.dll` takes the configuration as an argument. **Use `Rls_Log`** — it is
what the released binary is built with, and it is the one that writes
`voice\ed_voice.log`. `Release` compiles with `LOG_NOLOG` and stays silent, which
makes the troubleshooting steps above impossible to follow. `Debug` and `Test`
exist for the unit tests.

Output lands in `bin\<Configuration>\`. The end-user tool `svkit.exe`
(extract original from `.dat`, apply diff, verify) lives in the install kit under
`tools/src/` with its own one-line build script.

The scripts read `VCVARS` and `YYTHUNKS` from the environment and fall back to
the usual locations; set them if yours differ.

    set VCVARS=...\VC\Auxiliary\Build\vcvars32.bat
    set YYTHUNKS=...\YY_Thunks_for_WinXP.obj

Verified as far as this repository can be: with `extlibs` absent, every source
file compiles and the build stops only on the two third-party headers above.

---

## Support

This is published as-is. I am not able to take on ongoing maintenance —
please treat it as a snapshot of something that worked on one machine.
Issues are welcome as a record for other people, but I may not respond
to them. The licence is GPLv3, so if you want to fix something, fork it
and go ahead; you do not need my permission or involvement.

---

## Licence

GPLv3, inherited from SoraVoice. See [`LICENSE`](LICENSE).

Modifications in this fork are listed in [`docs/changes.md`](docs/changes.md).

Game assets — voice files, scripts, executables — are **not** covered by this
licence and are **not** distributed here. You need your own copy of the game,
and the voice files extracted from your own copy of *Trails in the Sky the
3rd Evolution* or an equivalent source.

---

## How this was built

A record of the work, including the approaches that failed and why, is in
[`docs/development-log.md`](docs/development-log.md).

## Credits

- **ZhenjianYang** — [SoraVoice](https://github.com/ZhenjianYang/SoraVoice),
  which everything here is built on.
- The **Chinese voice-patch authors** — their scripts carry the voice-ID
  assignments that made it possible to verify the Japanese placement
  mechanically instead of by ear.
- **EDDecompiler** — scenario decompiler/recompiler.
