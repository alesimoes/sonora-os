// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two AudioTaps sonora-phone runs with: drivers/jack's listening client
// on the engine's monitor pair, or (--test-tone, for tests without an audio
// server) a 440 Hz tone paced by the steady clock.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/jack_tap.h"
#include "sonora/phone/audio_tap.h"

namespace sonora::phone {

class ToneTap final : public AudioTap {
public:
    explicit ToneTap(uint32_t rate = 48000);
    bool has_audio() const override { return true; }
    uint32_t sample_rate() const override { return rate_; }
    std::size_t read(float* interleaved, std::size_t frames) override;
    void maintain(uint64_t now_ns) override;

private:
    uint32_t rate_;
    uint64_t start_ns_ = 0;
    uint64_t now_ns_ = 0;
    uint64_t produced_ = 0;
    double phase_ = 0.0;
};

class JackAudioTap final : public AudioTap {
public:
    JackAudioTap();
    bool has_audio() const override { return tap_.joined(); }
    uint32_t sample_rate() const override { return tap_.joined() ? tap_.sample_rate() : 0; }
    std::size_t read(float* interleaved, std::size_t frames) override;
    void maintain(uint64_t now_ns) override;

private:
    JackTap tap_;
    uint64_t next_try_ns_ = 0;
    uint64_t next_join_ns_ = 0;
};

}  // namespace sonora::phone
