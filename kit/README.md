# SoraVoice for the Japanese PC release of *Trails in the Sky FC* — install kit

A kit that makes the **Japanese PC edition** of 英雄伝説 空の軌跡 FC (`ED6_WIN.exe`, official update
**1.0.4.7** applied) play the Evolution voice acting. Built on
[SoraVoice (Lite)](https://github.com/ZhenjianYang/SoraVoice) by ZhenjianYang.

日本語: `README_ja.md`

## What is NOT in this kit
No voice files (ogg), no scenario files (`._SN`), no game executable, no official updater.
All of that belongs to Nihon Falcom. What you find here is code we wrote, "original → modified"
**diff data** (contains no text), and instructions.
**The kit never modifies the game executable** — it only adds files. Delete `DSOUND.dll` and the
`voice` folder and the game is exactly as it was.

## Requirements
- Japanese PC *Trails in the Sky FC* with official update 1.0.4.7 applied
  (other versions are detected and refused, per file)
- The voice files `voice/ogg/chXXXXXXXXXX.ogg` (31,368 files), **supplied by you**. How to obtain
  them is out of scope here
- Windows (tested on Windows 11; the bundled tool is built to run on Windows XP as well)

## Steps (three)
1. Extract the kit and put your voice files (`ch*.ogg`) into the kit's `voice\ogg\`
   (if they are already in the game's `voice\ogg\`, leave them there)
2. Double-click `インストール.bat`; when asked, drag the game folder (the one containing
   `ED6_WIN.exe`) onto the window and press Enter
   (if you extracted the kit inside the game folder it is found automatically)
3. A column of `[OK]` and "終わりました" (done) means you are finished. If voices are reported
   missing, put them in `voice\ogg` and run the bat again — it can be re-run any number of times

To switch the mod off temporarily use `MODを無効化・有効化.bat` (it just renames DSOUND.dll).

## What it does
- Copies `bin\` (DSOUND.dll, voice\ed_voice.dll, ...) into the game folder
- For each scenario, **extracts the original from your `ED6_DT01.dat`** (Falcom decompression),
  applies the diff from `patch\`, checks the SHA-256, and writes it to `voice\scena\`.
  If the original differs (other version) that file is skipped and reported
- One map whose script exceeds 64 KB (T4136) is left untouched and voiced through `voice_table.bin`
  (a lookup table keyed by message bytes)
- No network access. The only file written is `voice\ed_voice.log` inside the game folder

## Numbers
- ~34,500 voiced pages (28,667 distinct voice files placed in scripts; a further 677 via the table for the one map)
- 303 scenario files patched (the rest stay original)
- A handful of deliberate rewordings remain; 11 voices are intentionally silenced (5 mismatch the line, 6 have no audio in the source set); 3 pairs are chained (voice_follow)
- 93 voices present in the Evolution script are not placed (45 have no matching line in the PC release, 37 have no free slot, 9 are silent song dummies, 2 are duplicates of the same scene)

## Personal information
The mod performs no network communication. The only file it writes is `voice\ed_voice.log`.
The release contains no personal information of the author.

## Updates
**This is a one-time release. No further updates or support are planned.**
Bug reports are read, but a fix is not promised.

## On the use of AI
The analysis, the code, the verification tooling and this document were produced together with
Claude (Anthropic) via Claude Code. Every claim was checked against real hardware, the bytes the
game actually loads, and a third party's (Chinese release) placement — but please read this as you
would any patch from a stranger, and report what breaks.

## Credits and thanks
See `CREDITS.md`. Without the code and data those before us made public, the Japanese release would
never have spoken. Thank you to all of them.

## License
`ed_voice.dll` / `DSOUND.dll` derive from SoraVoice: GPLv3 (`LICENSE`); source in `src\` (or the
release repository). `tools\svkit`, the bats and the documents may be treated the same way.
