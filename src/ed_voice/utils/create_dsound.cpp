#include "create_dsound.h"

#include <Windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <cstdio>

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include "utils/log.h"

namespace {
constexpr int kMaxPathLen = 512;
constexpr char kDllPath[] = R"(%systemroot%\System32\dsound.dll)";
constexpr char kSTR_DirectSoundCreate8[] = "DirectSoundCreate8";
using CallDSCreate = decltype(DirectSoundCreate8);

// The game's own IDirectSound device (captured by the DSOUND proxy before StartUp).
// When set, we reuse it for voice playback instead of creating a second device,
// so that on Windows XP voice and BGM share one mixer and don't fight over the
// limited hardware audio channels (which caused BGM to drop out when a voice started).
void* g_game_dsound = nullptr;

// Record once at startup which audio path was taken, so it can be confirmed on the
// real machine even with the non-logging build. One write at init; not in the hot path.
void WriteModeMarker(const char* mode) {
    if (auto* f = std::fopen("voice/ed_voice_mode.txt", "w")) {
        std::fprintf(f, "audio-device: %s\n", mode);
        std::fclose(f);
    }
}

// ---- BGM cursor-stall monitor (diagnostic; active only in dsound-proxy mode) ------------------
// Goal: mechanically prove whether the BGM actually stops when a voice starts, without recording.
// In dsound-proxy mode the game hands us its IDirectSound (SetGameDSound). We hook that device's
// CreateSoundBuffer (v1 vtable slot 3) to capture the buffers the game creates, then a ~1 ms thread
// watches each large playing buffer's play cursor. Over a sliding window we compare how far the
// cursor ACTUALLY advanced against how far real time says it SHOULD have. A shortfall means the
// buffer produced less audio than wall-clock time elapsed = an actual output stall = the audible BGM
// dropout. Logged via the shared LOG timestamp so it lines up with the "New PlayID" voice-start
// lines: a stall right after a voice start is the drop, measured in ms. Voice playback is unaffected
// (it runs on waveOut); this only reads the game's buffers.
typedef HRESULT(STDMETHODCALLTYPE* CreateSoundBuffer_t)(
    IDirectSound*, LPCDSBUFFERDESC, LPDIRECTSOUNDBUFFER*, LPUNKNOWN);
CreateSoundBuffer_t g_orig_csb = nullptr;

constexpr DWORD  kMinTrackBytes   = 88200;   // ~0.5 s @ 44100/stereo/16-bit: targets BGM, skips SEs
constexpr double kWindowMs        = 120.0;   // sliding window for the rate check
constexpr double kDeficitThreshMs = 15.0;    // report if the buffer under-ran real time by this much
constexpr double kDebounceMs      = 250.0;   // at most one report per this interval per buffer
// XP drives DirectSound buffers through the hardware mixer (the very path this project fights), and
// hammering it at 1 kHz from a second thread was enough to take the game down. 2 ms halves that
// pressure; the deficit math is timestamp-based, so the measurement is unaffected.
constexpr int    kPollMs          = 2;

struct TrackedBuf {
    IDirectSoundBuffer* buf;
    DWORD bytes;                 // buffer size
    DWORD bps;                   // avg bytes/sec (bytes <-> ms conversion)
    bool  active;                // was playing at the previous poll
    bool  dead;                  // polling faulted once -> stop touching this buffer
    DWORD last_pos;
    static constexpr int R = 300;
    ULONGLONG t[R];              // ring of poll timestamps (QPC)
    DWORD     d[R];              // ring of per-poll cursor deltas (bytes)
    int head;
    int count;
    ULONGLONG last_report;
};

std::mutex g_mon_mtx;
std::vector<TrackedBuf*> g_bufs;
std::atomic<bool> g_mon_started{ false };
ULONGLONG g_qpf = 0;

inline ULONGLONG QpcNow() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (ULONGLONG)t.QuadPart; }
inline double QpcMs(ULONGLONG a, ULONGLONG b) {
    return g_qpf ? (double)(b - a) * 1000.0 / (double)g_qpf : 0.0;
}

// Reading a game buffer from this thread can fault on XP: AddRef keeps the COM object alive, but not
// the underlying hardware mixer resource, which the game can tear down between our two calls. Guard
// the DirectSound calls with SEH so a fault costs us that one buffer's monitoring instead of taking
// the whole game down. Deliberately free of C++ objects so __try/__except is legal in this function.
enum PollRc { kPollFault = 0, kPollIdle, kPollPlaying };
static PollRc SafePoll(IDirectSoundBuffer* buf, DWORD* play) {
    __try {
        DWORD status = 0;
        if (buf->GetStatus(&status) != DS_OK) return kPollIdle;
        if (!(status & DSBSTATUS_PLAYING)) return kPollIdle;
        DWORD wr = 0;
        if (buf->GetCurrentPosition(play, &wr) != DS_OK) return kPollIdle;
        return kPollPlaying;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return kPollFault;
    }
}

void MonitorThread() {
    timeBeginPeriod(1);
    LOG("[BGMMON] monitor thread started (poll %dms, window %.0fms, report deficit >= %.0fms)",
        kPollMs, kWindowMs, kDeficitThreshMs);
    std::vector<TrackedBuf*> snap;
    while (true) {
        Sleep(kPollMs);
        {
            // Snapshot, then release: never hold g_mon_mtx across a DirectSound call. The previous
            // version held it for a whole sweep, so the game's thread stalled inside
            // CreateSoundBuffer waiting on us.
            std::scoped_lock lock(g_mon_mtx);
            snap = g_bufs;
        }
        ULONGLONG now = QpcNow();
        for (auto* tb : snap) {
            if (tb->dead) continue;
            DWORD play = 0;
            PollRc rc = SafePoll(tb->buf, &play);
            if (rc == kPollFault) {
                tb->dead = true;
                LOG("[BGMMON] buffer 0x%08X faulted while polling; dropped from monitoring",
                    (unsigned)tb->buf);
                continue;
            }
            if (rc == kPollIdle) { tb->active = false; continue; }
            if (!tb->active) {                                   // (re)started: reset window
                tb->active = true; tb->last_pos = play; tb->head = 0; tb->count = 0;
                continue;
            }
            DWORD delta = (play + tb->bytes - tb->last_pos) % tb->bytes;
            tb->last_pos = play;
            tb->t[tb->head] = now; tb->d[tb->head] = delta;
            tb->head = (tb->head + 1) % TrackedBuf::R;
            if (tb->count < TrackedBuf::R) tb->count++;
            if (tb->bps == 0) continue;

            DWORD sum = 0; ULONGLONG oldest = now; int n = 0;    // sum deltas within the window
            for (int i = 0; i < tb->count; i++) {
                int idx = (tb->head - 1 - i + TrackedBuf::R) % TrackedBuf::R;
                if (QpcMs(tb->t[idx], now) > kWindowMs) break;
                sum += tb->d[idx]; oldest = tb->t[idx]; n++;
            }
            double span = QpcMs(oldest, now);
            if (span < kWindowMs * 0.8) continue;                // need a (near-)full window first
            double expected_bytes = span / 1000.0 * tb->bps;
            double deficit_ms = (expected_bytes - (double)sum) / tb->bps * 1000.0;
            if (deficit_ms >= kDeficitThreshMs && QpcMs(tb->last_report, now) > kDebounceMs) {
                tb->last_report = now;
                LOG("[BGMMON] *** BGM STALL ~%.0f ms  (buf=0x%08X avgBps=%u, over last %.0fms)",
                    deficit_ms, (unsigned)tb->buf, tb->bps, span);
            }
        }
    }
}

void StartMonitorIfNeeded() {
    bool expected = false;
    if (!g_mon_started.compare_exchange_strong(expected, true)) return;
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_qpf = (ULONGLONG)f.QuadPart;
    std::thread(MonitorThread).detach();
}

HRESULT STDMETHODCALLTYPE Hook_CreateSoundBuffer(
        IDirectSound* self, LPCDSBUFFERDESC desc, LPDIRECTSOUNDBUFFER* out, LPUNKNOWN unk) {
    HRESULT hr = g_orig_csb ? g_orig_csb(self, desc, out, unk) : E_FAIL;
    if (SUCCEEDED(hr) && out && *out && desc && desc->dwBufferBytes >= kMinTrackBytes) {
        DWORD bps = desc->lpwfxFormat ? desc->lpwfxFormat->nAvgBytesPerSec : 0;
        (*out)->AddRef();                    // hold a ref so the pointer can't dangle if game frees it
        auto* tb = new TrackedBuf{};
        tb->buf = *out; tb->bytes = desc->dwBufferBytes; tb->bps = bps;
        {
            std::scoped_lock lock(g_mon_mtx);
            g_bufs.push_back(tb);
        }
        LOG("[BGMMON] tracking buffer 0x%08X bytes=%u avgBps=%u (~%.1fs)",
            (unsigned)*out, desc->dwBufferBytes, bps, bps ? (double)desc->dwBufferBytes / bps : 0.0);
    }
    return hr;
}

void InstallCsbHook(void* ds) {
    if (!ds || g_orig_csb) return;
    void** vtbl = *reinterpret_cast<void***>(ds);   // IDirectSound v1: slot 3 = CreateSoundBuffer
    DWORD oldp = 0;
    if (VirtualProtect(&vtbl[3], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldp)) {
        g_orig_csb = reinterpret_cast<CreateSoundBuffer_t>(vtbl[3]);
        vtbl[3] = reinterpret_cast<void*>(&Hook_CreateSoundBuffer);
        VirtualProtect(&vtbl[3], sizeof(void*), oldp, &oldp);
        LOG("[BGMMON] CreateSoundBuffer hooked on game IDirectSound 0x%08X (orig=0x%08X)",
            (unsigned)ds, (unsigned)g_orig_csb);
        StartMonitorIfNeeded();
    } else {
        LOG("[BGMMON] VirtualProtect failed; cannot hook CreateSoundBuffer");
    }
}
}  // namespace

// The BGM monitor is diagnostic only. It hooks the game's CreateSoundBuffer, AddRefs every large
// buffer, and logs one line per buffer. A map load creates ~90 of them in a burst, so the game
// blocks inside CreateSoundBuffer for a synchronous log write each time (~14 ms each on a USB
// drive = over a second of stall), on top of holding refs the game expects to have freed. That
// matched the crash on entering the Rolent guild in SC and the same symptom in FC.
// Its question is already answered (voice-caused BGM stalls = 0), so it is OFF by default.
// Set to 1 to bring it back for diagnosis.
#ifndef SV_ENABLE_BGM_MONITOR
#define SV_ENABLE_BGM_MONITOR 0
#endif

void utils::SetGameDSound(void* pGameDS) {
    g_game_dsound = pGameDS;
#if SV_ENABLE_BGM_MONITOR
    if (pGameDS) {
        InstallCsbHook(pGameDS);       // start watching the game's BGM buffer for actual stalls
    }
#endif
}

void* utils::CreateDSound8(void* hwnd) {
    // Preferred path: reuse the game's own DirectSound device so voice and BGM share a single
    // output stream (avoids a separate HDMI stream that re-syncs the link and cuts the BGM).
    if (g_game_dsound) {
        reinterpret_cast<IUnknown*>(g_game_dsound)->AddRef();
        WriteModeMarker("shared");
        return g_game_dsound;
    }

    // Fallback: create our own device (original working behavior).
    if (!hwnd) {
        return nullptr;
    }

    char buff[kMaxPathLen + 1];
    ExpandEnvironmentStringsA(kDllPath, buff, sizeof(buff));
    auto dsound_dll = LoadLibraryA(buff);
    if (!dsound_dll) {
        return nullptr;
    }

    auto pDirectSoundCreate8 = (CallDSCreate*)GetProcAddress(dsound_dll, kSTR_DirectSoundCreate8);
    if (pDirectSoundCreate8) {
        IDirectSound8* pDS8 = NULL;
        if (DS_OK == pDirectSoundCreate8(NULL, &pDS8, NULL)) {
            if (DS_OK == pDS8->SetCooperativeLevel(reinterpret_cast<HWND>(hwnd), DSSCL_PRIORITY)) {
                WriteModeMarker("own");
                return pDS8;
            }
            pDS8->Release();
        }
    }
    FreeLibrary(dsound_dll);
    return nullptr;
}

void utils::StartKeepAliveBuffer(void* pDS) {
    if (!pDS) {
        return;
    }
    auto* pDS8 = reinterpret_cast<IDirectSound8*>(pDS);

    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 2;
    wfx.nSamplesPerSec = 44100;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = static_cast<WORD>(wfx.nChannels * wfx.wBitsPerSample / 8);
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

    DSBUFFERDESC desc{};
    desc.dwSize = sizeof(desc);
    // GLOBALFOCUS: keep the stream alive even if the game window loses focus.
    desc.dwFlags = DSBCAPS_GLOBALFOCUS;
    desc.dwBufferBytes = wfx.nAvgBytesPerSec / 2;  // 0.5s of silence, looped forever
    desc.lpwfxFormat = &wfx;

    IDirectSoundBuffer* buf = nullptr;
    if (DS_OK != pDS8->CreateSoundBuffer(&desc, &buf, nullptr) || !buf) {
        return;
    }
    LPVOID p1 = nullptr; DWORD b1 = 0; LPVOID p2 = nullptr; DWORD b2 = 0;
    if (DS_OK == buf->Lock(0, desc.dwBufferBytes, &p1, &b1, &p2, &b2, 0)) {
        if (p1) { ZeroMemory(p1, b1); }
        if (p2) { ZeroMemory(p2, b2); }
        buf->Unlock(p1, b1, p2, b2);
    }
    // Loop forever; intentionally never released so the output stream stays open.
    buf->Play(0, 0, DSBPLAY_LOOPING);
}
