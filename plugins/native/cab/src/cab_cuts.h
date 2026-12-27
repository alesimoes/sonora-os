// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Cab's low and high cut (ADR-0392): second-order Butterworth, matched
// designs, on the cabinet's sound only. At its end stop a cut is out of
// circuit and touches no sample, so a session from before them is unchanged;
// it comes in and goes out over 10 ms.
#pragma once

#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/rt.h"

namespace sonora::native::cab {

class CabCuts {
public:
    static constexpr std::uint32_t kMaxChannels = 2;
    static constexpr double kLowOffHz = 20.0;
    static constexpr double kHighOffHz = 20000.0;

    void prepare(double sample_rate) noexcept;
    void reset() noexcept SONORA_RT;
    // Moves to these corners over `samples`; 0 jumps, in or out at once.
    void set(double low_hz, double high_hz, std::uint32_t samples) noexcept SONORA_RT;
    // False: process() would change nothing and need not be called.
    bool active() const noexcept SONORA_RT { return low_.live() || high_.live(); }
    // In place, from `offset` on.
    void process(float* const* io, std::uint32_t channels, std::uint32_t offset, std::uint32_t frames) noexcept SONORA_RT;

private:
    struct Cut {
        dsp::Shape shape = dsp::Shape::HighPass;
        bool on = false;
        double hz = 0.0;
        dsp::LinearSmoother amount;  // 0 out, 1 in
        dsp::SvfRamp ramp;
        dsp::SvfState state[kMaxChannels];

        bool live() const noexcept SONORA_RT { return amount.current() != 0.0 || amount.target() != 0.0; }
        void set(bool want, double to_hz, double rate, std::uint32_t samples) noexcept SONORA_RT;
        void process(float* const* io, std::uint32_t channels, std::uint32_t offset, std::uint32_t frames) noexcept SONORA_RT;
    };

    double rate_ = 48000.0;
    Cut low_, high_;
};

}  // namespace sonora::native::cab
