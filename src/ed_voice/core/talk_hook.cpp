#include "core/talk_hook.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <cstdio>
#include <cstring>

#include "core/voice_table.h"
#include "utils/log.h"

namespace {

constexpr int kOpAnonymousTalk = 0x54;
constexpr int kOpChrTalk = 0x5B;
constexpr int kOpNpcTalk = 0x5C;

// One entry per supported executable. FC and SC run the same script VM -- the
// opcodes and the ScriptCtx layout are identical -- so only the addresses differ:
// the dispatch table, the three Talk handlers, and where the VM object keeps its
// array of loaded scena. Every RVA below was read off the shipped executable;
// Install() re-checks the handlers before writing anything, so a build that is
// not listed here (or a patched one) simply leaves the game alone.
struct Profile {
    const char* name;
    unsigned table_rva;
    unsigned table_count;
    unsigned rva_anonymous_talk;
    unsigned rva_chr_talk;
    unsigned rva_npc_talk;
    unsigned scena_base_array;   // offset of the scena pointer array in the VM object
};

constexpr Profile kProfiles[] = {
    { "SC 1.0.2.1", 0x15EE34, 219, 0x72900, 0x72E00, 0x72EA0, 0x428 },
    { "FC 1.0.4.7", 0x11C82C, 188, 0x60540, 0x60960, 0x609E0, 0x02C },
};

// The scena header carries its own name at 0x0A ("T0121.x"), which is how the
// buffer is identified. Keying on "the scena the game loaded most recently"
// does not work -- the game pulls in further scena right after a map loads.
constexpr unsigned kNameOffset = 0x0A;
constexpr int kMaxText = 512;
constexpr unsigned kMaxScena = 0x10000;

// The VM's per-script context. Only the two fields the dispatcher fills in
// just before the call are of interest.
struct ScriptCtx {
    unsigned char pad0[2];
    unsigned char slot;      // +2: which loaded scena
    unsigned char pad3[3];
    unsigned short offset;   // +6: byte offset of the opcode within it
};

// The scena base pointers live in an array inside the VM object, at an offset
// that differs per game. Set by Install() from the profile that matched.
unsigned g_scena_base_array = 0;

void** g_table = nullptr;
unsigned g_table_count = 0;
void* g_orig[0x100] = { nullptr };
bool g_installed = false;

constexpr int kLogLimit = 200;
int g_logged = 0;

talk_hook::PlayFn g_play = nullptr;

// Reading out of the scena is safe in practice, but a stray pointer must not
// take the game down. Kept free of C++ objects so __try is allowed.
int SafeString(const unsigned char* p, unsigned char* out, int cap) {
    int n = 0;
    __try {
        while (n < cap) {
            unsigned char c = p[n];
            if (c == 0) break;
            out[n] = c;
            n++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return n;
}

// T4101 and T4101_1 have byte-identical headers, so the name alone cannot
// tell them apart. What does: the nine covered scena come straight out of the
// .dat and carry no voice tags at all, while every scena served from
// voice/scena has them. Scanning for one tag settles it.
// No caching here: the game reuses scena buffers, so the same address can
// hold T4101 one moment and T4101_1 (same header!) the next. A stale cached
// answer would let the tagged variant through the gate. The scan is a single
// 64KB pass, well under a millisecond, so just do it every time.
bool LooksTagFree(const unsigned char* base) {
    bool tagfree = true;
    __try {
        for (unsigned i = 0; i + 8 < kMaxScena; i++) {
            if (base[i] != '#') continue;
            unsigned j = i + 1;
            while (j < i + 8 && base[j] >= '0' && base[j] <= '9') j++;
            if (j > i + 1 && base[j] == 'v') {
                tagfree = false;
                break;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return tagfree;
}

// How many times this exact message appears earlier in the scena. Identical
// lines do occur -- a receptionist's stock reply, "はい、毎度あり！" -- and the
// table tells them apart by the order they appear in the file.
int OccurrenceBefore(const unsigned char* base, unsigned limit,
                     const unsigned char* text, int len) {
    if (len <= 0 || limit == 0 || (unsigned)len >= limit) return 0;
    int n = 0;
    unsigned end = limit - len;
    __try {
        for (unsigned i = 0; i < end; i++) {
            if (base[i] == text[0] && std::memcmp(base + i, text, len) == 0) {
                n++;
                i += len - 1;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

// Where the text sits relative to the opcode is not fixed: AnonymousTalk has
// both a `54 <text>` and a `54 <u16> <text>` form, and NpcTalk carries a
// speaker name of its own before the text. Try each and let the table decide.
int TextStarts(const unsigned char* base, unsigned offset, unsigned* out) {
    int n = 0;
    out[n++] = offset + 1;
    out[n++] = offset + 3;
    __try {
        const unsigned char* p = base + offset + 3;
        for (int i = 0; i < 64; i++) {
            if (p[i] == 0) {
                out[n++] = offset + 3 + i + 1;
                break;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

void __cdecl OnTalk(int op, void* self, void* ctx_) {
    if (!self || !ctx_ || !voice_table::IsLoaded()) return;

    const ScriptCtx* ctx = (const ScriptCtx*)ctx_;
    unsigned slot = ctx->slot;
    unsigned offset = ctx->offset;
    if (slot >= 0x40) return;

    const unsigned char* base =
            *(const unsigned char* const*)((const char*)self + g_scena_base_array + slot * 4);
    if (!base) return;

    // Identify the scena from its own header. Everything is gated on this, so
    // the 695 scena that carry their own tags are never touched.
    unsigned char name[voice_table::kFileNameLen] = { 0 };
    if (SafeString(base + kNameOffset, name, voice_table::kFileNameLen - 1) <= 0) return;
    int file = voice_table::FileIndex((const char*)name);
    if (file < 0) return;
    if (!LooksTagFree(base)) return;

    unsigned starts[4];
    int ns = TextStarts(base, offset, starts);
    for (int i = 0; i < ns; i++) {
        if (starts[i] >= kMaxScena) continue;
        unsigned char text[kMaxText];
        int len = SafeString(base + starts[i], text, kMaxText);
        if (len < 2) continue;

        // Always count, never as an optimisation only when the table says the
        // text is duplicated: the generator counts every occurrence in the
        // file, including ones inside other messages, so the two have to use
        // the same rule or the index drifts.
        int occ = OccurrenceBefore(base, starts[i], text, len);
        const char* vids = nullptr;
        int count = voice_table::Lookup(file, text, len, occ, &vids);
        if (count <= 0) continue;

        if (g_logged < kLogLimit) {
            g_logged++;
            LOG("TalkHook: HIT %s op=%02X off=%u +%u occ=%d -> %s (%d page(s))",
                name, op, offset, starts[i] - offset, occ, vids, count);
        }
        if (g_play) g_play(vids, count);
        return;
    }

    if (g_logged < kLogLimit) {
        g_logged++;
        LOG("TalkHook: miss %s op=%02X off=%u cands=%d", name, op, offset, ns);
    }
}

// Each stub leaves the frame exactly as the dispatcher built it and tail-jumps
// to the handler it replaced, so the game behaves identically.
//   at entry: [esp] = return address, [esp+4] = ScriptCtx*, ecx = VM object
//   after pushad (32 bytes): the argument sits at [esp+0x24]
void* g_orig_anonymous_talk = nullptr;
void* g_orig_chr_talk = nullptr;
void* g_orig_npc_talk = nullptr;

__declspec(naked) void StubAnonymousTalk() {
    __asm {
        pushad
        mov  eax, [esp + 0x24]
        push eax
        push ecx
        push 0x54
        call OnTalk
        add  esp, 12
        popad
        jmp  dword ptr[g_orig_anonymous_talk]
    }
}

__declspec(naked) void StubChrTalk() {
    __asm {
        pushad
        mov  eax, [esp + 0x24]
        push eax
        push ecx
        push 0x5B
        call OnTalk
        add  esp, 12
        popad
        jmp  dword ptr[g_orig_chr_talk]
    }
}

__declspec(naked) void StubNpcTalk() {
    __asm {
        pushad
        mov  eax, [esp + 0x24]
        push eax
        push ecx
        push 0x5C
        call OnTalk
        add  esp, 12
        popad
        jmp  dword ptr[g_orig_npc_talk]
    }
}

}  // namespace

void talk_hook::SetPlayCallback(PlayFn fn) { g_play = fn; }

void talk_hook::WantDump(const char*) {}

void talk_hook::Install() {
    if (g_installed) return;

    HMODULE mod = GetModuleHandleA(nullptr);
    if (!mod) {
        LOG("TalkHook: no module handle");
        return;
    }
    const char* mbase = (const char*)mod;

    struct Want { int op; unsigned rva; void* stub; void** orig; };

    // Pick the profile whose three handlers are all where it says they are. That
    // check is what makes this safe on an executable we do not know: a build that
    // matches nothing is left completely untouched.
    const Profile* prof = nullptr;
    void** table = nullptr;
    Want want[3] = {};
    for (const Profile& p : kProfiles) {
        void** t = (void**)(mbase + p.table_rva);
        const Want w[3] = {
            { kOpAnonymousTalk, p.rva_anonymous_talk, (void*)StubAnonymousTalk, &g_orig_anonymous_talk },
            { kOpChrTalk,       p.rva_chr_talk,       (void*)StubChrTalk,       &g_orig_chr_talk },
            { kOpNpcTalk,       p.rva_npc_talk,       (void*)StubNpcTalk,       &g_orig_npc_talk },
        };
        bool all = true;
        for (const Want& x : w) {
            if (t[x.op] != (const void*)(mbase + x.rva)) {
                all = false;
                break;
            }
        }
        if (all) {
            prof = &p;
            table = t;
            for (int i = 0; i < 3; i++) want[i] = w[i];
            break;
        }
        LOG("TalkHook: %s does not match (op 5B is %08X, wanted %08X)",
            p.name, (unsigned)(size_t)t[kOpChrTalk],
            (unsigned)(size_t)(mbase + p.rva_chr_talk));
    }
    if (!prof) {
        LOG("TalkHook: no known executable matched -- leaving the game alone");
        return;
    }

    DWORD old = 0;
    if (!VirtualProtect(table, prof->table_count * sizeof(void*), PAGE_READWRITE, &old)) {
        LOG("TalkHook: VirtualProtect failed, %lu", GetLastError());
        return;
    }
    for (const Want& w : want) {
        g_orig[w.op] = table[w.op];
        *w.orig = table[w.op];
        table[w.op] = w.stub;
    }
    VirtualProtect(table, prof->table_count * sizeof(void*), old, &old);

    g_table = table;
    g_table_count = prof->table_count;
    g_scena_base_array = prof->scena_base_array;
    g_installed = true;
    LOG("TalkHook: installed for %s on AnonymousTalk/ChrTalk/NpcTalk"
        " (table at %08X, scena array +%X)",
        prof->name, (unsigned)(size_t)table, prof->scena_base_array);
}

void talk_hook::Uninstall() {
    if (!g_installed || !g_table) return;
    DWORD old = 0;
    if (VirtualProtect(g_table, g_table_count * sizeof(void*), PAGE_READWRITE, &old)) {
        for (int op = 0; op < 0x100; op++) {
            if (g_orig[op]) g_table[op] = g_orig[op];
        }
        VirtualProtect(g_table, g_table_count * sizeof(void*), old, &old);
    }
    g_installed = false;
    LOG("TalkHook: uninstalled");
}
