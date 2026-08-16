// waveOut backend for SoundBuffer — PERSISTENT single device.
//
// Why this exists (XP + NVIDIA HDMI): the previous waveOut backend opened a *fresh* waveOut device
// (waveOutOpen) for every voice line and closed it (waveOutClose) when the line ended. On XP with an
// NVIDIA HDMI audio endpoint, opening an output stream from idle forces the digital link to
// re-synchronize, which briefly drops the game's BGM. Whether it drops depends on the gap since the
// previous voice (endpoint still "warm" vs. gone idle) -> the BGM stop appeared intermittently.
//
// Fix: open ONE waveOut device for the whole session and keep it playing continuously (silence
// between voices). The HDMI endpoint is then acquired exactly once and never re-synced per voice.
// Each voice REUSES the device instead of open/close:
//   * waveOutReset  -> stops playback AND rewinds the sample position to 0. That zero-rewind is what
//                      lets us keep the player's per-voice "cursor starts at 0" assumption intact
//                      (the old per-voice design got a fresh device whose position was naturally 0).
//   * zero the ring + re-queue the chunks -> playback resumes; the player writes voice PCM ahead of
//     the cursor exactly as before.
// The device handle is never closed between voices, so the endpoint stays up and BGM is not disturbed.
//
// The SoundBuffer interface still models one looping ring of N sub-buffers with a play cursor. Here
// that ring lives in the persistent device; each per-voice WaveOutSoundBuffer is a thin facade that
// "takes over" the device (BeginVoice) and, when destroyed, hands it back to looping silence
// (EndVoice). SC drives this strictly one voice at a time (sora_voice.cpp calls StopAll before every
// Play, and Player serializes create/destroy under its map mutexes), so a single shared ring is safe.

#include "sound_buffer.h"

#define NOMINMAX
#include <Windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>
#include <memory>

#include "utils/log.h"

#pragma comment(lib, "winmm.lib")

namespace {
using player::SoundBuffer;
using player::WaveFormat;
using player::BuffByte;
using player::kVolumeMax;

constexpr int kBufferNum = 4;               // sub-buffers in the virtual ring (player refills these)
constexpr int kSamplesSingleBuffer = 24000; // samples per sub-buffer
constexpr int kChunkSamples = 3000;         // waveOut chunk granularity (re-queue unit)
constexpr int kTotalSamples = kBufferNum * kSamplesSingleBuffer;

// A writable view onto one sub-buffer region of the virtual looping buffer.
class BufferView : public SoundBuffer::Buffer {
public:
    BufferView(BuffByte* p, int samples) : p_{ p }, samples_{ samples } {}
    BuffByte* Get() const override { return p_; }
    int Samples() const override { return samples_; }
private:
    BuffByte* const p_;
    const int samples_;
};

// ------------------------------------------------------------------------------------------------
// Process-lifetime waveOut device: one output stream, opened once, kept looping forever.
// Intentionally leaked (never destroyed) — see CreateSoundBuffer. That avoids any waveOutClose /
// thread-join during DLL unload or process teardown, and the OS reclaims the device on exit.
// ------------------------------------------------------------------------------------------------
class WaveOutDevice {
public:
    // Returns the singleton, opening it (or reopening it on a format change) for `wf`. Null on failure.
    static WaveOutDevice* Acquire(const WaveFormat& wf);

    int block() const { return block_; }
    BuffByte* ring() { return big_.data(); }

    // Take the device over for a new voice: rewind to sample 0, clear the ring to silence, keep
    // looping. The player then writes voice PCM ahead of the cursor. `notify` is wired later via
    // SetNotify (the player calls AddPositionsEvent after construction), so start with none.
    void BeginVoice() {
        std::scoped_lock lock(mtx_);
        notify_event_ = nullptr;             // never signal a stale (previous voice's) event
        RewindAndLoopSilenceLocked();
    }
    // Voice finished: stop signaling the player and fall back to looping silence (endpoint stays warm).
    void EndVoice() {
        std::scoped_lock lock(mtx_);
        notify_event_ = nullptr;
        RewindAndLoopSilenceLocked();
    }
    void SetNotify(utils::RawEvent e) {
        std::scoped_lock lock(mtx_);
        notify_event_ = e;
    }

    int GetPosition() const {
        MMTIME t{};
        t.wType = TIME_SAMPLES;
        if (waveOutGetPosition(hwo_, &t, sizeof(t)) != MMSYSERR_NOERROR) {
            return 0;
        }
        DWORD samp = 0;
        if (t.wType == TIME_SAMPLES) {
            samp = t.u.sample;
        } else if (t.wType == TIME_BYTES) {
            samp = t.u.cb / block_;
        }
        return static_cast<int>(samp % kTotalSamples);
    }

    // Voice volume is applied in software to the decoded PCM (see player.cpp), NOT here.
    // waveOutSetVolume looked right, but MSDN is explicit that per-stream volume is optional: on a
    // device without WAVECAPS_VOLUME the call moves the whole wave output instead of just our stream.
    // On XP the game's DirectSound BGM is mixed through that same wave path (KMixer), so setting the
    // voice to 30% dragged the BGM down to 30% with it. Never touch the device volume.
    void SetVolume(int /*volume*/) const {}

private:
    bool SameFormat(const WaveFormat& wf) const {
        return fmt_set_ && fmt_.channels == wf.channels && fmt_.samples_per_sec == wf.samples_per_sec
            && fmt_.bits_per_sample == wf.bits_per_sample && fmt_.block_align == wf.block_align;
    }

    bool OpenLocked(const WaveFormat& wf) {
        if (hwo_) {  // format change: tear the old device down and reopen (never happens in SC)
            waveOutReset(hwo_);
            for (auto& h : headers_) {
                waveOutUnprepareHeader(hwo_, &h, sizeof(WAVEHDR));
            }
            waveOutClose(hwo_);
            hwo_ = nullptr;
            headers_.clear();
        }
        block_ = wf.block_align;
        fmt_ = wf;
        fmt_set_ = true;

        WAVEFORMATEX wfx{};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = wf.channels;
        wfx.nSamplesPerSec = wf.samples_per_sec;
        wfx.wBitsPerSample = wf.bits_per_sample;
        wfx.nBlockAlign = wf.block_align;
        wfx.nAvgBytesPerSec = wf.avg_bytes_per_sec;
        wfx.cbSize = 0;

        LOG("waveOut(persistent): opening (%dch %dHz %dbit)...",
            wf.channels, wf.samples_per_sec, wf.bits_per_sample);
        if (!done_event_) {
            done_event_ = CreateEvent(nullptr, FALSE, FALSE, nullptr);
            if (!done_event_) {
                LOG("waveOut(persistent): CreateEvent failed");
                return false;
            }
        }
        MMRESULT mr = waveOutOpen(&hwo_, WAVE_MAPPER, &wfx, reinterpret_cast<DWORD_PTR>(done_event_), 0,
                                  CALLBACK_EVENT);
        LOG("waveOut(persistent): waveOutOpen mr=%u hwo=0x%08X", (unsigned)mr, (unsigned)hwo_);
        if (mr != MMSYSERR_NOERROR) {
            hwo_ = nullptr;
            return false;
        }

        big_.assign(static_cast<size_t>(kTotalSamples) * block_, 0);
        const int nchunks = (kTotalSamples + kChunkSamples - 1) / kChunkSamples;
        headers_.resize(nchunks);
        for (int i = 0; i < nchunks; i++) {
            int start = i * kChunkSamples;
            int n = std::min(kChunkSamples, kTotalSamples - start);
            headers_[i] = {};
            headers_[i].lpData = reinterpret_cast<LPSTR>(big_.data() + static_cast<size_t>(start) * block_);
            headers_[i].dwBufferLength = static_cast<DWORD>(n) * block_;
            waveOutPrepareHeader(hwo_, &headers_[i], sizeof(WAVEHDR));
        }

        // Start continuous looping playback (silence) and the worker (once).
        for (auto& h : headers_) {
            waveOutWrite(hwo_, &h, sizeof(WAVEHDR));
        }
        if (!running_) {
            running_ = true;
            worker_ = std::thread(&WaveOutDevice::Loop, this);
            worker_.detach();  // runs for the process lifetime; device is leaked, never joined
        }
        LOG("waveOut(persistent): ready, looping silence (%d chunks).", nchunks);
        return true;
    }

    // Rewind the hardware position to 0, silence the ring, and re-queue every chunk so the loop keeps
    // running. Called with mtx_ held. waveOutReset stops playback (hardware is idle when it returns),
    // so zeroing the ring here cannot tear an in-flight read.
    void RewindAndLoopSilenceLocked() {
        if (!hwo_) {
            return;
        }
        waveOutReset(hwo_);                                  // stop + flush + position -> 0
        std::fill(big_.begin(), big_.end(), static_cast<char>(0));
        for (auto& h : headers_) {
            waveOutWrite(hwo_, &h, sizeof(WAVEHDR));          // re-queue (headers stay prepared)
        }
    }

    // Worker: re-queue finished chunks forever (keeps the loop alive) and, while a voice is active,
    // wake the player to refill ahead. Between voices notify_event_ is null -> just loops silence.
    void Loop() {
        while (running_) {
            WaitForSingleObject(done_event_, 50);
            if (!running_) {
                break;
            }
            utils::RawEvent notify = nullptr;
            {
                std::scoped_lock lock(mtx_);
                if (!hwo_) {
                    continue;
                }
                for (auto& h : headers_) {
                    if (h.dwFlags & WHDR_DONE) {
                        waveOutWrite(hwo_, &h, sizeof(WAVEHDR));
                    }
                }
                notify = notify_event_;
            }
            if (notify) {
                SetEvent(reinterpret_cast<HANDLE>(notify));
            }
        }
    }

    HWAVEOUT hwo_ = nullptr;
    HANDLE done_event_ = nullptr;
    int block_ = 0;
    WaveFormat fmt_{};
    bool fmt_set_ = false;

    std::vector<char> big_;            // the virtual looping buffer (player writes into it)
    std::vector<WAVEHDR> headers_;     // waveOut chunks tiling big_
    std::thread worker_;
    std::atomic<bool> running_{ false };
    utils::RawEvent notify_event_ = nullptr;
    mutable std::mutex mtx_;           // guards hwo_/headers_/big_/notify_event_ vs the worker

    WaveOutDevice() = default;
    WaveOutDevice(const WaveOutDevice&) = delete;
    WaveOutDevice& operator=(const WaveOutDevice&) = delete;
};  // WaveOutDevice

std::mutex g_singleton_mtx;
WaveOutDevice* g_dev = nullptr;        // intentionally leaked (see CreateSoundBuffer)

WaveOutDevice* WaveOutDevice::Acquire(const WaveFormat& wf) {
    std::scoped_lock singleton_lock(g_singleton_mtx);
    if (!g_dev) {
        g_dev = new WaveOutDevice();
    }
    std::scoped_lock dev_lock(g_dev->mtx_);
    if (!g_dev->hwo_ || !g_dev->SameFormat(wf)) {
        if (!g_dev->OpenLocked(wf)) {
            return nullptr;
        }
    }
    return g_dev;
}

// Per-voice facade: borrows the persistent device, gives the player the same ring geometry it always
// saw. Construction takes the device over for this voice; destruction returns it to looping silence.
class WaveOutSoundBuffer : public SoundBuffer {
public:
    explicit WaveOutSoundBuffer(WaveOutDevice* dev) : dev_{ dev }, block_{ dev->block() } {
        dev_->BeginVoice();
    }
    ~WaveOutSoundBuffer() override {
        dev_->EndVoice();
    }

    int GetBuffersNum() const override { return kBufferNum; }
    int GetSamplesSingleBuffer() const override { return kSamplesSingleBuffer; }
    int GetSamplesAllBuffers() const override { return kTotalSamples; }

    std::unique_ptr<Buffer> GetBufferForWrite(int buffer_index) const override {
        if (buffer_index < 0 || buffer_index >= kBufferNum) {
            return nullptr;
        }
        BuffByte* p = dev_->ring() + static_cast<size_t>(buffer_index) * kSamplesSingleBuffer * block_;
        return std::make_unique<BufferView>(p, kSamplesSingleBuffer);
    }
    int GetPosition() const override { return dev_->GetPosition(); }

    bool Play() const override { return true; }   // device is already looping from BeginVoice
    bool Stop() const override { return true; }    // release is handled in the destructor (EndVoice)

    bool SetVolume(int volume) const override {
        dev_->SetVolume(volume);
        return true;
    }
    bool AddPositionsEvent(utils::RawEvent event, const std::vector<int>& /*pos*/) const override {
        // WOM_DONE fires at chunk boundaries; the worker forwards it as the player's refill signal.
        dev_->SetNotify(event);
        return true;
    }

private:
    WaveOutDevice* const dev_;
    const int block_;

    WaveOutSoundBuffer(const WaveOutSoundBuffer&) = delete;
    WaveOutSoundBuffer& operator=(const WaveOutSoundBuffer&) = delete;
};  // WaveOutSoundBuffer

}  // namespace

std::unique_ptr<SoundBuffer> player::SoundBuffer::CreateSoundBuffer(void* /*pDS*/, const WaveFormat& wave_format) {
    WaveOutDevice* dev = WaveOutDevice::Acquire(wave_format);
    if (!dev) {
        return nullptr;
    }
    return std::make_unique<WaveOutSoundBuffer>(dev);
}

void player::SoundBuffer::PrewarmDevice(const WaveFormat& wave_format) {
    // Just open the persistent device now (loops silence until the first voice writes real PCM).
    WaveOutDevice::Acquire(wave_format);
}
