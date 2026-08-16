#ifndef ED_VOICE_CORE_VOICE_TABLE_H
#define ED_VOICE_CORE_VOICE_TABLE_H

#include <cstdint>

// Tagless voice lookup for the scena that cannot carry voice tags.
//
// Nine scena exceed the 64KB limit imposed by the format's 16-bit offsets once
// tags are inserted, so the game loads the untagged original out of the .dat
// and the voice has to come from an external table.
//
// The key is the message text itself. Byte offsets are deliberately not used:
// the tagged scena this table is generated from were produced by decompiling
// and recompiling, which lays the file out differently from Falcom's original,
// so positions do not carry over. The text does -- verified byte for byte
// against a dump of what the game actually loads.
namespace voice_table {

constexpr int kMaxPages = 8;
constexpr int kVidLen = 8;
constexpr int kFileNameLen = 16;

// Loads voice/voice_table.bin. Safe to call when the file is absent.
void Load();
bool IsLoaded();

// Loads voice/voice_exclude.txt: ids that must never play because the Evolution
// line they came from says something the game's own text does not (a reversed
// direction, a different count, an extra clause). Safe to call when absent.
void LoadExcludes();
bool IsExcluded(const char* vid);

// Loads voice/voice_follow.txt: pairs of ids where Evolution split one of the
// game's lines into two recordings. The game shows a single page, so the second
// has no tag and would never play; FollowUp() gives it to the player to start
// once the first finishes. Safe to call when the file is absent.
void LoadFollows();
const char* FollowUp(const char* vid);

// Index of the scena the table covers, or -1. `name` is the 0x0A field of the
// loaded scena ("T0121.x"), which identifies the buffer no matter what else
// the game has loaded since.
int FileIndex(const char* name);

// `text` is the message, `occurrence` distinguishes identical messages within
// the same scena. Returns how many voice ids the message has, 0 on a miss;
// `*out_vids` points at `count` NUL-padded ids of kVidLen bytes each.
int Lookup(int file, const uint8_t* text, int len, int occurrence,
           const char** out_vids);

// True when the scena holds more than one message with this exact text, so the
// caller knows it has to work out which one this is.
bool HasDuplicate(int file, const uint8_t* text, int len);

}  // namespace voice_table

#endif  // ED_VOICE_CORE_VOICE_TABLE_H
