#include "core/voice_table.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "utils/log.h"

namespace {

constexpr char kTableFilename[] = "voice/voice_table.bin";
constexpr unsigned kMagic = 0x37545653;  // 'SVT7', little endian
using voice_table::kVidLen;
using voice_table::kMaxPages;
using voice_table::kFileNameLen;

#pragma pack(push, 1)
struct Entry {
    unsigned long long hash;
    unsigned short file;
    unsigned short occ;
    unsigned first;
    unsigned count;
};
#pragma pack(pop)

std::vector<char> g_files;     // kFileNameLen bytes per covered scena
std::vector<Entry> g_entries;  // sorted by (hash, occ)
std::vector<char> g_vids;

constexpr unsigned long long kFnvOffset = 14695981039346656037ULL;
constexpr unsigned long long kFnvPrime = 1099511628211ULL;

unsigned long long HashOf(const unsigned char* p, int n) {
    unsigned long long h = kFnvOffset;
    for (int i = 0; i < n; i++) h = (h ^ p[i]) * kFnvPrime;
    return h;
}

// First entry with this hash, or nullptr.
const Entry* FindFirst(unsigned long long h) {
    size_t lo = 0, hi = g_entries.size();
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (g_entries[mid].hash < h) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return (lo < g_entries.size() && g_entries[lo].hash == h)
                   ? &g_entries[lo] : nullptr;
}

}  // namespace

// Lines where the Evolution script and the game's own text disagree in a way the
// voice cannot survive -- a reversed direction (東 for 西), a different count, or
// a whole clause the line does not have. Playing those makes the voice say the
// wrong thing, so the ids are listed in voice/voice_exclude.txt and skipped.
// Nothing in the scena changes; deleting the file restores every voice.
namespace {
std::vector<std::string> g_excluded;   // sorted, 10-digit ids

constexpr char kExcludeFilename[] = "voice/voice_exclude.txt";

// The ids in these files are the resolved 10-digit ones, not the short ids the
// table stores, so kVidLen (8) is too small to hold them. Reading with kVidLen
// silently truncated every entry to 8 characters, and the lookup -- which is
// done with the full 10-digit id -- then never matched: both the exclude list
// and the split-line list loaded fine and did nothing at all.
constexpr int kMaxIdLen = 15;

// Reads one run of digits, at most kMaxIdLen of them.
int ReadId(const char*& p, char* out) {
    int n = 0;
    while (n < kMaxIdLen && *p >= '0' && *p <= '9') out[n++] = *p++;
    out[n] = '\0';
    return n;
}
}  // namespace

void voice_table::LoadExcludes() {
    g_excluded.clear();
    FILE* f = std::fopen(kExcludeFilename, "rb");
    if (!f) return;
    char line[64];
    while (std::fgets(line, sizeof(line), f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == ';') continue;
        char id[kMaxIdLen + 1] = { 0 };
        int n = ReadId(const_cast<const char*&>(p), id);
        if (n > 0) g_excluded.emplace_back(id, n);
    }
    std::fclose(f);
    std::sort(g_excluded.begin(), g_excluded.end());
    g_excluded.erase(std::unique(g_excluded.begin(), g_excluded.end()),
                     g_excluded.end());
    LOG("VoiceTable: %u voice(s) excluded by %s",
        (unsigned)g_excluded.size(), kExcludeFilename);
}

bool voice_table::IsExcluded(const char* vid) {
    if (g_excluded.empty() || !vid || !vid[0]) return false;
    return std::binary_search(g_excluded.begin(), g_excluded.end(),
                              std::string(vid));
}

// Evolution sometimes splits one of the game's lines into two recordings -- the
// thief's calling card in T2102_1, "エステル……" / "霧降り峡谷だよ。" in C1400.
// The game shows it as a single page, so only the first would ever play. These
// pairs let the second start as soon as the first finishes.
// A file rather than the scena, because the second voice has no tag anywhere.
namespace {
std::vector<std::pair<std::string, std::string>> g_follow;   // sorted by first

constexpr char kFollowFilename[] = "voice/voice_follow.txt";
}  // namespace

void voice_table::LoadFollows() {
    g_follow.clear();
    FILE* f = std::fopen(kFollowFilename, "rb");
    if (!f) return;
    char line[128];
    while (std::fgets(line, sizeof(line), f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == ';') continue;
        char a[kMaxIdLen + 1] = { 0 }, b[kMaxIdLen + 1] = { 0 };
        const char* q = p;
        if (ReadId(q, a) == 0) continue;
        while (*q && (*q < '0' || *q > '9')) q++;
        if (ReadId(q, b) == 0) continue;
        g_follow.emplace_back(a, b);
    }
    std::fclose(f);
    std::sort(g_follow.begin(), g_follow.end());
    LOG("VoiceTable: %u split line(s) from %s",
        (unsigned)g_follow.size(), kFollowFilename);
}

const char* voice_table::FollowUp(const char* vid) {
    if (g_follow.empty() || !vid || !vid[0]) return nullptr;
    auto it = std::lower_bound(g_follow.begin(), g_follow.end(),
                               std::string(vid),
                               [](const std::pair<std::string, std::string>& e,
                                  const std::string& k) { return e.first < k; });
    return (it != g_follow.end() && it->first == vid) ? it->second.c_str() : nullptr;
}

bool voice_table::IsLoaded() { return !g_entries.empty(); }

void voice_table::Load() {
    g_files.clear();
    g_entries.clear();
    g_vids.clear();

    FILE* f = std::fopen(kTableFilename, "rb");
    if (!f) {
        LOG("VoiceTable: %s not found, tagless lookup disabled", kTableFilename);
        return;
    }

    unsigned head[4] = { 0, 0, 0, 0 };
    if (std::fread(head, sizeof(head), 1, f) != 1 || head[0] != kMagic) {
        LOG("VoiceTable: bad magic 0x%08X in %s (want SVT7)", head[0], kTableFilename);
        std::fclose(f);
        return;
    }
    unsigned n_file = head[1], n_entry = head[2], n_vid = head[3];
    if (n_file == 0 || n_file > 64 || n_entry == 0 || n_entry > 200000
        || n_vid < n_entry || n_vid > 400000) {
        LOG("VoiceTable: implausible counts %u/%u/%u", n_file, n_entry, n_vid);
        std::fclose(f);
        return;
    }

    g_files.resize((size_t)n_file * kFileNameLen);
    g_entries.resize(n_entry);
    g_vids.resize((size_t)n_vid * kVidLen);
    size_t a = std::fread(g_files.data(), kFileNameLen, n_file, f);
    size_t b = std::fread(g_entries.data(), sizeof(Entry), n_entry, f);
    size_t c = std::fread(g_vids.data(), kVidLen, n_vid, f);
    std::fclose(f);

    if (a != n_file || b != n_entry || c != n_vid) {
        LOG("VoiceTable: truncated (%u/%u, %u/%u, %u/%u)",
            (unsigned)a, n_file, (unsigned)b, n_entry, (unsigned)c, n_vid);
        g_files.clear(); g_entries.clear(); g_vids.clear();
        return;
    }
    for (unsigned i = 0; i < n_entry; i++) {
        const Entry& e = g_entries[i];
        if (e.file >= n_file || e.count == 0 || e.count > kMaxPages
            || (size_t)e.first + e.count > n_vid) {
            LOG("VoiceTable: entry %u out of range", i);
            g_files.clear(); g_entries.clear(); g_vids.clear();
            return;
        }
    }

    char names[16 * 20] = { 0 };
    int p = 0;
    for (unsigned i = 0; i < n_file && p < (int)sizeof(names) - 18; i++) {
        p += std::sprintf(names + p, "%s ", &g_files[(size_t)i * kFileNameLen]);
    }
    LOG("VoiceTable: loaded %u entries for %u scena (%s), %u voice ids",
        n_entry, n_file, names, n_vid);
}

int voice_table::FileIndex(const char* name) {
    if (g_files.empty() || !name || !name[0]) return -1;
    for (size_t i = 0; i < g_files.size() / kFileNameLen; i++) {
        if (std::strncmp(name, &g_files[i * kFileNameLen], kFileNameLen - 1) == 0) {
            return (int)i;
        }
    }
    return -1;
}

bool voice_table::HasDuplicate(int file, const uint8_t* text, int len) {
    if (g_entries.empty() || len <= 0) return false;
    const Entry* e = FindFirst(HashOf(text, len));
    if (!e) return false;
    int n = 0;
    for (const Entry* p = e; p < &g_entries[0] + g_entries.size()
                             && p->hash == e->hash; p++) {
        if (p->file == file) n++;
    }
    return n > 1;
}

int voice_table::Lookup(int file, const uint8_t* text, int len, int occurrence,
                        const char** out_vids) {
    if (out_vids) *out_vids = nullptr;
    if (g_entries.empty() || file < 0 || len <= 0) return 0;

    const Entry* e = FindFirst(HashOf(text, len));
    if (!e) return 0;
    for (const Entry* p = e; p < &g_entries[0] + g_entries.size()
                             && p->hash == e->hash; p++) {
        if (p->file == (unsigned short)file && p->occ == (unsigned short)occurrence) {
            if (out_vids) *out_vids = &g_vids[(size_t)p->first * kVidLen];
            return (int)p->count;
        }
    }
    return 0;
}
