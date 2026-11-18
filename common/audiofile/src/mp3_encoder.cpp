// SPDX-License-Identifier: GPL-3.0-or-later
// MP3 over libmp3lame (LAME, LGPL-2.0-or-later), behind the lossy seam
// (ADR-0182, ADR-0263). Linked as a shared library only (ADR-0263 §2); CMake
// compiles this file only when SONORA_MP3 found one. Worker thread only.
#ifdef SONORA_HAVE_MP3

#include <lame.h>

#include <vector>

#include "lossy_codecs.h"

namespace sonora {

namespace {

// CBR at the three rates the owner chose, or VBR V0/V2 (ADR-0263 §4).
bool cbr_allowed(uint32_t bitrate) {
    return bitrate == 320000 || bitrate == 256000 || bitrate == 192000;
}

// MPEG-1, 2 and 2.5 rates. Anything else is refused by name: no silent
// resample (ADR-0263 §4).
bool rate_allowed(uint32_t rate) {
    static const uint32_t rates[] = {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000};
    for (uint32_t r : rates) {
        if (r == rate) return true;
    }
    return false;
}

class Mp3FileEncoder : public LossyEncoder {
public:
    explicit Mp3FileEncoder(LossyByteSink& sink) : sink_(sink) {}
    ~Mp3FileEncoder() override {
        if (lame_ != nullptr) lame_close(lame_);
    }

    bool set_vbr_quality(int quality, std::string& error) override {
        if (quality != 0 && quality != 2) {
            error = "VBR is V0 or V2, not V" + std::to_string(quality);
            return false;
        }
        vbr_ = quality;
        return true;
    }

    bool open(uint32_t sample_rate, int channels, uint32_t bitrate, std::string& error) override {
        if (channels < 1 || channels > 2) {
            error = "takes mono or stereo, not " + std::to_string(channels) + " channels";
            return false;
        }
        if (!rate_allowed(sample_rate)) {
            error = "cannot hold " + std::to_string(sample_rate) +
                    " Hz (48000 Hz at most); bounce at 48 kHz or less";
            return false;
        }
        if (vbr_ == kLossyCbr && !cbr_allowed(bitrate)) {
            error = "CBR is 320, 256 or 192 kb/s, not " + std::to_string(bitrate / 1000) + " kb/s";
            return false;
        }
        lame_ = lame_init();
        if (lame_ == nullptr) {
            error = "LAME could not start";
            return false;
        }
        lame_set_in_samplerate(lame_, static_cast<int>(sample_rate));
        lame_set_out_samplerate(lame_, static_cast<int>(sample_rate));
        lame_set_num_channels(lame_, channels);
        lame_set_mode(lame_, channels == 1 ? MONO : JOINT_STEREO);
        // No Xing/LAME tag frame: it is written by seeking back to the
        // start, which a byte sink cannot do.
        lame_set_bWriteVbrTag(lame_, 0);
        if (vbr_ == kLossyCbr) {
            lame_set_VBR(lame_, vbr_off);
            lame_set_brate(lame_, static_cast<int>(bitrate / 1000));
        } else {
            lame_set_VBR(lame_, vbr_default);
            lame_set_VBR_q(lame_, vbr_);
        }
        if (lame_init_params(lame_) < 0) {
            error = "LAME refused " + std::to_string(channels) + " channels at " +
                    std::to_string(sample_rate) + " Hz";
            return false;
        }
        channels_ = channels;
        return true;
    }

    bool write(const float* in, std::size_t frames, std::string& error) override {
        while (frames > 0) {
            const std::size_t k = frames < kChunk ? frames : kChunk;
            // LAME's worst case for k frames (lame.h): 1.25 k + 7200 bytes.
            out_.resize(k + k / 4 + 7200);
            const int n = channels_ == 2
                ? lame_encode_buffer_interleaved_ieee_float(lame_, in, static_cast<int>(k),
                                                            out_.data(),
                                                            static_cast<int>(out_.size()))
                : lame_encode_buffer_ieee_float(lame_, in, in, static_cast<int>(k), out_.data(),
                                                static_cast<int>(out_.size()));
            if (n < 0) {
                error = "LAME failed to encode (" + std::to_string(n) + ")";
                return false;
            }
            if (n > 0 && !sink_.write(out_.data(), static_cast<std::size_t>(n), error)) return false;
            in += k * static_cast<std::size_t>(channels_);
            frames -= k;
        }
        return true;
    }

    bool finish(std::string& error) override {
        out_.resize(7200);
        const int n = lame_encode_flush(lame_, out_.data(), static_cast<int>(out_.size()));
        if (n < 0) {
            error = "LAME failed to flush (" + std::to_string(n) + ")";
            return false;
        }
        return n == 0 || sink_.write(out_.data(), static_cast<std::size_t>(n), error);
    }

private:
    static constexpr std::size_t kChunk = 4096;
    LossyByteSink& sink_;
    lame_global_flags* lame_ = nullptr;
    int vbr_ = kLossyCbr;
    int channels_ = 0;
    std::vector<unsigned char> out_;
};

}  // namespace

std::unique_ptr<LossyEncoder> make_mp3_encoder(LossyByteSink& sink) {
    return std::make_unique<Mp3FileEncoder>(sink);
}

}  // namespace sonora

#endif  // SONORA_HAVE_MP3
