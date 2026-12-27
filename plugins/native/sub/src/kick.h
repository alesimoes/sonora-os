// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Sub's kick mode: a triggered sine, not a divider. An onset is the fast
// envelope of the band (instant attack, 20 ms release) standing 6 dB above
// its own 60 ms average and above -40 dBFS; it must fall back before it can
// fire again, and never within 60 ms. The voice starts at zero phase, takes
// the hit's peak over its first 20 ms (one period of 50 Hz), and decays
// exponentially to -60 dB. No look-ahead: zero latency, the level rises with
// the hit. A new hit fades the old voice out over 5 ms instead of resetting
// its phase under it, which would click.
#pragma once

#include "sonora/rt.h"

namespace sonora::native {

class KickSub {
public:
    void prepare(double sample_rate) noexcept;
    void reset() noexcept;
    // Once per control block.
    void set(double freq_hz, double decay_s) noexcept SONORA_RT;
    // One band-limited input sample in, one sample of the sub out, at the
    // hit's own level.
    double tick(double band) noexcept SONORA_RT;

    bool triggered() const noexcept { return triggered_; }
    bool sounding() const noexcept { return cur_.env > 0.0 || fade_ > 0.0; }

private:
    struct Voice {
        double phase = 0.0, env = 0.0, peak = 0.0, level = 0.0;
        unsigned age = 0;
    };
    double run(Voice& v) noexcept SONORA_RT;

    double fs_ = 48000.0, inc_ = 0.0, decay_k_ = 0.0, decay_s_ = -1.0;
    double fast_k_ = 0.0, slow_a_ = 0.0, level_a_ = 0.0, fade_step_ = 0.0;
    double fast_ = 0.0, slow_ = 0.0, fade_ = 0.0;
    unsigned window_ = 0, holdoff_ = 0, since_ = 0;
    bool armed_ = true, triggered_ = false;
    Voice cur_, old_;
};

}  // namespace sonora::native
