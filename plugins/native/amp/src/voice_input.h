// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a voice does to the guitar before the first valve (ADR-0392), at the
// session's rate: the noise gate, one gain for every channel, and TIGHT, a
// second-order high-pass that keeps the lows out of the distortion.
#pragma once

#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::amp {

class VoiceInput {
public:
    static constexpr std::uint32_t kMaxChannels = 2;
    // The gate's bottom: at it the gate is out of circuit.
    static constexpr double kGateOffDb = -80.0;

    void prepare(double sample_rate) noexcept;
    void reset() noexcept SONORA_RT;
    // Ramps TIGHT over `samples`; 0 jumps.
    void set(double gate_db, double tight_hz, std::uint32_t samples) noexcept SONORA_RT;
    void process(float* const* io, std::uint32_t channels, std::uint32_t frames) noexcept SONORA_RT;

private:
    double gate_gain(double level) noexcept SONORA_RT;

    double rate_ = 48000.0;
    double tight_hz_ = 0.0;
    dsp::SvfRamp tight_;
    dsp::SvfState state_[kMaxChannels];
    bool gate_on_ = false;
    double open_at_ = 0.0;   // linear
    double env_ = 0.0, env_fall_ = 0.0;
    double gain_ = 1.0, rise_ = 0.0, fall_ = 0.0;
    bool open_ = false;
    std::uint32_t hold_ = 0, held_ = 0;
};

}  // namespace sonora::native::amp
