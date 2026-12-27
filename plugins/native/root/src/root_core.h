// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root's added signal (ADR-0413 sections 4 and 5). One band, or one sine,
// whose pitch glides from note to note and whose gain opens and closes with
// them; and the tail. The band works on each channel's own signal, the sine
// and the tail are mono.
#pragma once

#include <cstdint>

#include "root_tail.h"
#include "root_tone.h"
#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::root {

constexpr std::uint32_t kMaxCh = 2;

struct CoreSettings {
    double focus = 4.0;      // Q of the band
    double glide_s = 0.025;  // the gain's time constant; the pitch's follows it
    double tail_s = 0.0;     // T60, 0: none
    double tail_share = 0.0;  // the tail's level against the boost, 0..1
    bool generate = false;
};

class RootCore {
public:
    void prepare(double sample_rate) noexcept;
    void reset() noexcept;
    // Every `frames` samples: the note asked for (under kLowestNoteHz: none).
    void control(double note_hz, const CoreSettings& s, std::uint32_t frames) noexcept SONORA_RT;
    // `gain`: the bell's gain less one, or the sine's level against the input.
    void tick(const double* x, std::uint32_t channels, double gain, double* added) noexcept SONORA_RT;
    // The note asked for, 0 for none.
    double sounding_hz() const noexcept { return target_; }

private:
    double opened() noexcept;

    double fs_ = 48000.0;
    CoreSettings settings_;
    double target_ = 0.0, hz_ = 0.0;
    // Two equal one-poles: no corner in the gain where a note starts or ends.
    double gate1_ = 0.0, gate_ = 0.0, gate_a_ = 0.0;
    dsp::SvfRamp band_;
    dsp::SvfState state_[kMaxCh];
    RootTone tone_;
    RootTail tail_;
    double tail_mix_ = 0.0, tail_step_ = 0.0;
    double mean_ = 0.0, mean_a_ = 0.0;       // the input's power
    double power_ = 0.0, power_fall_ = 0.0;  // the same, falling slowly
};

}  // namespace sonora::native::root
