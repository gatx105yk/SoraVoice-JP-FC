#ifndef __PLAYER_DECODER_DOWNMIX_H__
#define __PLAYER_DECODER_DOWNMIX_H__

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

#include "player/decoder.h"
#include "player/player_base.h"

namespace player {

// Presents an already-open multi-channel 16-bit decoder as a MONO 16-bit source by averaging the
// channels of each frame. The persistent waveOut device is opened once at 48000/mono/16bit; a
// multi-channel voice (e.g. ed6501.ogg, a 2ch song) would otherwise force that device to reopen at a
// new format, which briefly drops the game's BGM on XP + NVIDIA HDMI. Downmixing on the fly keeps
// every voice at the device format so the device never reopens. Frame count and sample rate are
// unchanged, so the player's cursor/position math is unaffected.
class MonoDownmixDecoder : public Decoder {
public:
    explicit MonoDownmixDecoder(std::unique_ptr<Decoder> inner) : inner_{ std::move(inner) } {
        const WaveFormat& vf = inner_->GetWaveFormat();
        in_channels_ = vf.channels < 1 ? 1 : vf.channels;
        wave_format_ = vf;
        wave_format_.channels = 1;
        wave_format_.block_align = static_cast<std::uint16_t>(vf.bits_per_sample / 8);
        wave_format_.avg_bytes_per_sec = wave_format_.samples_per_sec * wave_format_.block_align;
        samples_total_ = inner_->SamplesTotal();
        samples_read_ = 0;
    }
    bool Open(const char*) override { return true; }  // inner decoder is already open
    void Close() override { inner_->Close(); }
    int Read(BuffByte* buff, int samples_count) override {
        if (!buff || samples_count <= 0) {
            return 0;
        }
        // Match Ogg::Read: silence the whole requested mono region, then fill the frames we decode.
        std::fill_n(buff, static_cast<size_t>(samples_count) * wave_format_.block_align, BuffByte{ 0 });
        const size_t need = static_cast<size_t>(samples_count) * in_channels_;  // int16 units
        if (scratch_.size() < need) {
            scratch_.resize(need);
        }
        const int frames = inner_->Read(reinterpret_cast<BuffByte*>(scratch_.data()), samples_count);
        const std::int16_t* in = scratch_.data();
        std::int16_t* out = reinterpret_cast<std::int16_t*>(buff);
        for (int i = 0; i < frames; i++) {
            int sum = 0;
            for (int c = 0; c < in_channels_; c++) {
                sum += in[static_cast<size_t>(i) * in_channels_ + c];
            }
            out[i] = static_cast<std::int16_t>(sum / in_channels_);
        }
        samples_read_ += frames;
        return frames;
    }
    ~MonoDownmixDecoder() override = default;

private:
    std::unique_ptr<Decoder> inner_;
    int in_channels_ = 2;
    std::vector<std::int16_t> scratch_;
};

// Presents any 16-bit decoder as a STEREO 16-bit source, averaging down to one channel first and
// then writing that sample to both. Every voice in SC is mono, so without this the persistent
// waveOut device opens at 1ch and stays mono for the whole session; on XP the game's DirectSound
// BGM is mixed through that same wave path (KMixer), which collapses the BGM to mono and drops its
// apparent level. Emitting stereo keeps the device at one fixed format -- still no mid-session
// reopen, which is what the downmix was for -- while leaving the output stereo.
// Frame count and sample rate are unchanged, so the player's cursor math is unaffected.
class StereoUpmixDecoder : public Decoder {
public:
    explicit StereoUpmixDecoder(std::unique_ptr<Decoder> inner) : inner_{ std::move(inner) } {
        const WaveFormat& vf = inner_->GetWaveFormat();
        in_channels_ = vf.channels < 1 ? 1 : vf.channels;
        wave_format_ = vf;
        wave_format_.channels = 2;
        wave_format_.block_align = static_cast<std::uint16_t>(2 * (vf.bits_per_sample / 8));
        wave_format_.avg_bytes_per_sec = wave_format_.samples_per_sec * wave_format_.block_align;
        samples_total_ = inner_->SamplesTotal();
        samples_read_ = 0;
    }
    bool Open(const char*) override { return true; }  // inner decoder is already open
    void Close() override { inner_->Close(); }
    int Read(BuffByte* buff, int samples_count) override {
        if (!buff || samples_count <= 0) {
            return 0;
        }
        std::fill_n(buff, static_cast<size_t>(samples_count) * wave_format_.block_align,
                    BuffByte{ 0 });
        const size_t need = static_cast<size_t>(samples_count) * in_channels_;  // int16 units
        if (scratch_.size() < need) {
            scratch_.resize(need);
        }
        const int frames = inner_->Read(reinterpret_cast<BuffByte*>(scratch_.data()), samples_count);
        const std::int16_t* in = scratch_.data();
        std::int16_t* out = reinterpret_cast<std::int16_t*>(buff);
        for (int i = 0; i < frames; i++) {
            int sum = 0;
            for (int c = 0; c < in_channels_; c++) {
                sum += in[static_cast<size_t>(i) * in_channels_ + c];
            }
            const std::int16_t v = static_cast<std::int16_t>(sum / in_channels_);
            out[static_cast<size_t>(i) * 2] = v;
            out[static_cast<size_t>(i) * 2 + 1] = v;
        }
        samples_read_ += frames;
        return frames;
    }
    ~StereoUpmixDecoder() override = default;

private:
    std::unique_ptr<Decoder> inner_;
    int in_channels_ = 1;
    std::vector<std::int16_t> scratch_;
};

}  // namespace player

#endif  // __PLAYER_DECODER_DOWNMIX_H__
