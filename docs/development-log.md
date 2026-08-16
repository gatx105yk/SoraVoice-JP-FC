# Development log — FC

FC was ported after SC, so most of the hard problems were already solved. What
follows is what carried over, what did **not**, and the mistakes that were
specific to this port.

The SC log covers the shared groundwork — the 64 KB limit, the external voice
table, the BGM dropout, the dsound export bug. This one assumes that.

---

## What transferred unchanged

`ed_voice.dll` finds its patch points by scanning for byte patterns at startup,
so the whole audio side needed no work:

- persistent waveOut device (BGM dropout fix)
- software voice volume
- stereo output
- the twelve-export DSOUND proxy

The same binary serves both games. Only the data and the installer differed.

### Which game the DLL thinks it is attached to

Worth being precise about, because the enum names are misleading.

The Japanese release — FC **and** SC — matches `scan_group_sora.cpp`, which sets
`global.info.game = GameSora`. `GameTitsFC` and `GameTitsSC3rd` are for the
English/Steam *Trails in the Sky* builds; `scan_group_tits.cpp` picks between
them with

```cpp
if (*(p + 9) == 0x46) {          // 'F'
    global.info.game = GameTitsFC;
} else {
    global.info.game = GameTitsSC3rd;
}
```

So **nothing in that enum distinguishes FC from SC on the Japanese release.**
Both are `GameSora`, and what actually differs is the voice payload sitting
next to the DLL and the executable profile in `talk_hook.cpp`
(FC 1.0.4.7 vs SC 1.0.2.1). The `[FC]` visible in the title bar comes from the
game's own window title, not from anything the DLL decided.

---

## What did not transfer, and cost the most

Everything below was found by **running the installer**, not by reading it.
Every one of these passed static review first.

### 1. The retirement list deleted files it had just installed

SC hardcodes nine oversized scripts to move out of `voice\scena`. FC's list
started as a copy of that idea with FC's four names.

But FC's situation had changed during development: after the displayed text was
left at the original wording, three of those files (`T4121` `T4137` `T3120`)
came in **under** 64 KB and were shipped in the payload. The fixed list did not
know that, so the installer copied them in and then immediately moved them out.
The result was a silent loss of voices in the Royal City guild, among others.

Fix: decide per file, at install time, by asking whether the payload contains
it.

```cpp
wsprintfW(mine, L"%s\\voice\\scena\\%s   ._SN", g_selfDir, kOversized[i]);
if (GetFileAttributesW(mine) != INVALID_FILE_ATTRIBUTES) continue;
```

This was later backported to SC, where it is currently a no-op but stops the
same trap if a script ever shrinks under the limit.

### 2. Version check still said 1.0.2.1

Three places. FC's official update is **1.0.4.7**. The installer stopped at a
dialog and went no further.

### 3. A signature check was still SC's

One of the installer's executable-signature checks had been carried over from
SC unchanged, so on FC it never matched and the step it guarded was quietly
skipped — "not applicable" reads like a normal outcome. (The step itself is not
part of the release: the install kit never touches the executable.)

### 4. `SHFileOperationW` copied nothing

The voice payload was copied with `SHFileOperationW`. Run without a message
pump it does nothing and reports no error, so **not one file was copied** while
the installer reported success.

Replaced with `FindFirstFileW` + `CopyFileW` recursion, which returns something
you can check. Also backported to SC — where the GUI installer had never been
run end to end, and had the same latent problem.

### 5. `\v`

While fixing the above, the SC source turned out to build its paths as

```cpp
wsprintfW(from, L"%s\voice\scena\%s   ._SN", ...);
```

`\v` is a vertical tab. The path was nonsense, so the retirement step had been
looking at a location that does not exist and doing nothing, silently, since it
was written. Introduced by patching the source through a shell where the
backslashes collapsed — and "verified" as a Python string rather than as C++.

---

## Data work specific to FC

### The `_1` split

Some scenes exist twice: `T4121` and `T4121_1`. Voice assignments were being
placed by position, and the split shifted everything after it, so two scenes had
their voices offset. Caught by comparing against the Chinese release's own
assignments rather than by ear.

### "35 missing scenes" — mostly imaginary

An early count claimed 35 scenes had no voices. Most were scenes that genuinely
have none in EVO either. The real number was small.

### Text is safe; assignment is what needs checking

FC's script had a round of corrections applied. Verifying that the displayed
text still matched the original — decompile, compare, recompile, compare bytes —
came back clean. The risk in this kind of work is not the text; it is which
voice ends up on which line.

---

## Cross-checking every line against the Evolution script

There is no voice-mapping for the Japanese FC release, so every assignment was
made by matching the original game's text against Evolution's script
(`out.msg`). That is the part most likely to be quietly wrong, so it was checked
end to end: walk all 401 scripts, resolve each `#NNNNNv` tag to a voice id, and
compare the message it sits on against what Evolution says that voice says.

### The failure worth recording: "4,695 lines cannot be voiced"

The first run agreed on **85.2%** of lines and produced a list of 4,695 lines
that existed only on the Evolution side. That was reported as a structural
limit — lines Evolution voices that the original release simply does not have,
nothing to be done.

It was wrong. Nearly all 4,695 were bugs in the checking tool, found only
because a player listened and said the on-screen text looked wrong — characters
missing, stray symbols. Four separate defects, all in text extraction:

1. **A CP932 trailing byte read as an opcode.** Scanning for one-byte opcodes
   hits the second byte of a two-byte character. 「ゼ」is `83 5B` and `0x5B` is
   `ChrTalk`; 「５」is `82 54` and `0x54` is `AnonymousTalk`. Text started
   mid-character, or lost its first character. Also, `NpcTalk`'s text start (the
   byte after the speaker name's NUL) was not a candidate at all, so the correct
   extraction never competed with the corrupt one.

2. **A colour code's argument read as a string terminator.** ED6 colour is
   `0x07` plus one argument byte, and that argument is genuinely `0x00`
   sometimes — 689 times in `out.msg`. Treating it as NUL truncated the line.
   Fixed by skipping `0x07` as two bytes and `0x1F` (item name) as three.

3. **Swallowing the next block.** A voice covers one page. Where the following
   block had no tag, extraction ran on into it, so voices looked like they
   overran their line. Cutting at `[x02]`/`[x03]` took that from 33 to 0.

4. **Treating `T2100_1` as part of `T2100`.** The `_1` scripts are real,
   separate scenes — 53 of them — and merging them let a `_1` voice land on a
   similar line in the parent. `T2100_1`'s 「どうしたの？」 was sitting on
   `T2100`'s 「どうしたのかしら？」. About 4,500 voices live in `_1` files, which
   is why this one dominated.

Agreement after each fix:

| | first run | (1) | (2) | (3) | (4) |
|---|---|---|---|---|---|
| original vs Evolution | 85.2% | 86.7% | 86.7% | 87.3% | **99.6%** |
| "Evolution only" | 4,695 | — | — | 4,089 | **26** |
| recoverable | 183 | 217 | 217 | 245 | **274** |

The lesson is not "check your string handling". It is that **a number produced
by a broken tool reads exactly like a finding.** 4,695 was specific, stable
across reruns, and had a plausible story attached. Nothing about it looked like
a bug, and no amount of re-reading the output would have caught it — it took
someone looking at the game.

Ear judgements made while the text was corrupt were re-examined afterwards: of
25 lines marked "wrong", 20 had been judged against broken text and the mark was
withdrawn.

### Re-checking with an independent implementation

The cross-check was then rewritten from the ED6 format rather than reusing any
of the code that generated the assignments, so that one wrong assumption could
not pass both sides.

| | |
|---|---|
| Tags placed across 401 scripts | 32,494 |
| Compared | 32,490, plus 4 recovered (below) — **100%** |
| Exact match, or one side contains the other | 99.6% |
| Differing lines put to a listening pass | 125, all judged |
| Assignments changed as a result | **0** |

The 4 recovered ones are a real limitation of the page-based walk: it takes one
voice per page, and a long letter can carry two on a single page. Four notice
boards do (`T2102_1` `T2101_1` `T2210` `T2210_1`). Both voices were placed
correctly; they were simply never being *looked* at. Nothing changed as a result,
but "the check silently skipped four" is worth more than the four.

### Checks that do not read the text at all

The comparison above proves the text lines up. It cannot prove the voice
*file* behind an id is the right one, because it only ever looks at the script.
Four properties settle that without reading a line of dialogue:

| | result |
|---|---|
| Voice id prefix ↔ `ChrTalk` speaker id, one-to-one | **99.97%** (23 speakers, 21 voice numbers) |
| Lip-sync frame count (30 fps) ↔ measured ogg duration | **r = 0.9932**, slope 0.9983, 99.4% within 1 s |
| Speaker in the original script ↔ speaker in Evolution | **99.91%** over 17,253 lines |
| Voice ids in the script that have no ogg | 6 (those lines are silent; harmless) |

The second is the strongest of them: lip-sync data lives in the script and
duration lives in the audio file, and they were authored independently. A slope
of 0.9983 across 28,661 voices means the id really does point at the audio the
script was written for.

The third took a correction of its own. It first came out at r = 0.9913 with a
long tail of outliers — a line the script said was 7.8 seconds against an ogg of
0.67. The lip-sync parser was attaching frames from *unvoiced* lines to the
previous voice. Ending the run at the statement boundary produced the figures
above. The correlation was never the problem; the parser was.

Voice ids are `<3-digit speaker><3-digit group><4-digit sequence>`, which is how
the first and third checks are possible at all — speaker and scene can be
recovered from the id without reading anything.

### Where it landed

Three lines are deliberately silenced (`voice_exclude.txt`), all cases where
Evolution's rewrite contradicts what is on screen: two directions reversed in
`R3100` (west/east — Evolution's map layout differs) and one head-count in
`T4121`. A fourth `T4121` head-count is silenced too, for consistency with the
first: leaving one of a pair audible would have the same meeting state two
different numbers.

---

## Installer testing

(This describes the earlier one-button installer used during development. The
release ships the install kit instead — see the README — which only adds files
and never modifies the executable.)

Three scenarios, all run for real:

| | result |
|---|---|
| fresh install from a stock 1.0.4.7 | 36 of 37 checks pass |
| install over an existing one | existing install detected and preserved |
| install over an older version | `T4121` / `T4137` / `T3120` restored to `scena`, only `T4136` retired |

The four bugs above were all found here. None of them were visible in review.

---

## Still outstanding

- **No full playthrough on real hardware.** The installer has been verified on
  XP; the game has not been played through with the mod attached. SC has 3+
  hours; FC does not.
- Long-session memory behaviour is unmeasured.
- Continuing from an existing save has not been tried.

---

## What this port taught, in one line

Static checks agreed with every one of the four bugs above. The installer had
never actually been run. Running it once found all four.
