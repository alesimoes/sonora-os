// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 1's question: was this mix already clipped or limited?
//
// Clipped: samples held at the highest level of the song. Converters and
// limiters without look-ahead leave runs of equal samples there; music does
// not, because the top of a wave moves from one sample to the next. Ten runs
// are asked for, so one bad edit is not a clipped mix.
//
// Limited: the peak is within 1 dB of full scale and less than 9 dB above the
// integrated loudness. A mix sent for mastering has more than that.
#pragma once

#include <cstdint>

#include "sonora/native/mastering2.h"
#include "sonora/rt.h"

namespace sonora::native::mastering2 {

class InputCheck {
public:
    void reset() noexcept SONORA_RT;
    void process(const float* const* in, std::uint32_t channels, std::uint32_t frames) noexcept SONORA_RT;
    // `integrated_lufs` of the same input over `seconds` of it.
    InputState state(double integrated_lufs, double seconds) const noexcept SONORA_RT;
    double peak() const noexcept { return peak_; }
    std::uint32_t flat_runs() const noexcept { return runs_; }

private:
    struct Channel {
        float last = 0.0f;
        std::uint32_t run = 0;  // equal samples so far, this one included
    };
    Channel ch_[2];
    double peak_ = 0.0;
    std::uint32_t runs_ = 0;  // at the present peak level
};

}  // namespace sonora::native::mastering2
