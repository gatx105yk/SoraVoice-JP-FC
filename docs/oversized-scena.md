# Voices in scripts that exceed 64 KB

## The limit

An ED6 scenario file (`._SN`) stores every internal offset as a **16-bit
value**. The header holds a table of `(value, offset)` pairs starting at `0x40`,
and function/label addresses throughout the file are 16-bit as well. Nothing in
the format can point past **65,535 bytes**.

Load a script bigger than that and the offsets wrap. The game does not fail
gracefully — it crashes as soon as the map is entered.

## Why voice tags push scripts over

SoraVoice marks a voiced line by inserting `#NNNNNv` into the message text.
Roughly 7 bytes per line, and a busy script has hundreds of lines.

## FC's situation: one script, not four

Four FC scripts went over the limit at first: `T4136` `T4121` `T4137` `T3120`.

They came back down for a reason that had nothing to do with this problem. FC's
scripts were originally rebuilt from the Evolution script (`out.msg`), which put
Evolution's wording on screen. That was changed: **the displayed text is now the
original game's text, and only the voice tags are inserted.** Evolution's
rewrites are usually longer than the original, so dropping them shrank the
files.

| script | tagged size | tags | outcome |
|---|---|---|---|
| T3120 | 57,179 | 578 | shipped in `voice\scena` |
| T4121 | 63,625 | 765 | shipped in `voice\scena` |
| T4137 | 63,664 | 335 | shipped in `voice\scena` |
| T4136 | 65,696 | — | **over the limit — external table** |

What ships:

| | |
|---|---|
| Scripts in `voice\scena` | 401, largest 63,664 bytes, **none over 64 KB** |
| Voice tags in them | 32,494 (28,206 distinct voices) |
| Handled by the external table | 1 script (`T4136.x`), 548 keys, 784 voices |

The installer decides per file at install time — it checks whether the payload
contains a given script rather than consulting a fixed list. A hardcoded list
was what made the installer delete `T4121` `T4137` `T3120` right after copying
them in; see [`development-log.md`](development-log.md).

## Approach that did not work

The obvious idea is to keep the tags in a side file keyed by position: "at byte
offset X in file Y, play voice Z."

It fails. The tagged scripts were produced by decompiling the originals and
recompiling them, and **the recompiler does not reproduce Falcom's byte
layout**. Offsets measured against the recompiled file do not match the file the
game actually loads from the `.dat` archive.

This is easy to fool yourself about: comparing the recompiled output against
another recompiled output agrees perfectly. The mistake only surfaces when you
dump what the game has in memory.

## What works: key on the message text

`voice_table.bin` maps

```
(script name, message bytes, occurrence index) -> [voice id, ...]
```

- **script name** comes from the loaded buffer itself — offset `0x0A` holds the
  script's own name (`"T4136.x"`). Tracking "the script the game loaded most
  recently" does not work; the game pulls in more scripts right after a map
  loads.
- **message bytes** are the raw text as it sits in the buffer, up to 512 bytes.
  Identical between the original and any recompile, because the text is the
  text.
- **occurrence index** disambiguates repeated lines — a stock reply appears many
  times in one file. Counted the same way on both sides: scan the buffer from
  the start and count exact matches before this position.

One entry can carry several voice ids: a message that spans pages needs one
voice per page. That is why 548 keys carry 784 voices.

The file is 17,264 bytes, magic `SVT7`.

## The hook

The VM dispatches opcodes through a table in writable `.data`. Three entries
matter:

| opcode | handler |
|---|---|
| `0x54` | `AnonymousTalk` |
| `0x5B` | `ChrTalk` |
| `0x5C` | `NpcTalk` |

The addresses differ per build, so `talk_hook.cpp` carries a profile per known
executable and picks the one that matches (image base `0x400000`):

| build | op table | entries | script base array |
|---|---|---|---|
| FC 1.0.4.7 | `0x0051C82C` | 188 | `this+0x02C` |
| SC 1.0.2.1 | `0x0055EE34` | 219 | `this+0x428` |

Each of the three entries is replaced with a naked stub that preserves the frame
the dispatcher built, calls the lookup, and tail-jumps to the original handler.
The game's behaviour is unchanged if the lookup misses.

The dispatcher hands over a script context; offset `+2` is the script slot, `+6`
the byte offset of the opcode.

Where the text sits relative to the opcode is not fixed — `AnonymousTalk` has
both a `54 <text>` and a `54 <u16> <text>` form, and `NpcTalk` carries a speaker
name before the text. The stub tries each candidate and lets the table decide.

Before touching anything the code verifies the three handlers are at their
expected addresses, so a different build is left alone.

### Telling apart scripts that share a name

`T4136` and `T4136_1` have byte-identical headers, so the name alone cannot
separate them. What does: **the script we cover comes straight out of the `.dat`
and contains no voice tags at all**, while every script served from
`voice/scena` has them. A single scan for one tag settles it.

Do not cache that answer against the buffer address — the game reuses buffers,
and a stale answer lets the tagged variant through the gate.

## Multi-page messages

A message splits into pages on `0x03`, and each page has its own voice. The
opcode fires once for the whole message, so pages after the first are queued and
released by the existing dialogue-advance hook.

## Verification

Checked with a second implementation written from the ED6 format rather than
from the code that generated the table, so that a wrong assumption cannot pass
both sides:

1. **Against the bytes the game actually loads.** A diagnostic build dumps the
   script buffer from memory and the table is run against that dump. This is the
   only check that proves the table matches reality rather than matching the
   toolchain that produced it.

2. **Against every message in the covered script.** 783 of 784 resolve to the
   right line. The one exception is a known Evolution rewrite —
   「来れない」 on screen, 「来られない」 in the voice — which is left in
   deliberately; the meaning is the same.

3. **Against the other 401 scripts.** Zero false positives — the gate rejects
   all of them, because they carry tags.
