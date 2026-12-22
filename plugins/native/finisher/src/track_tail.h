// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Track Finisher's own stages after the matches (ADR-0356 section 19),
// Modern's, in this order:
//
//   Width (mono below, side per band) -> high cut
//
// The processor asks neutral for both in Classic, and a neutral stage does
// not touch the buffer. Both are IIR: the tail adds no latency.
//
// Real time: prepare() sizes; reset() and finish() never allocate, lock or throw.
#pragma once

#include <cstdint>

#include "sonora/finisher/modern/band_width.h"
#include "sonora/finisher/modern/high_cut.h"
#include "sonora/rt.h"

namespace sonora::finisher {

class TrackTail {
public:
    struct Asks {
        modern::WidthAsk width;
        modern::HighCutAsk cut{modern::kHighCutOffHz, modern::HighCutSlope::Db48};
    };

    bool prepare(double sample_rate, std::uint32_t channels) noexcept {
        return width_.prepare(sample_rate, channels) && cut_.prepare(sample_rate, channels);
    }
    void reset() noexcept SONORA_RT {
        width_.reset();
        cut_.reset();
    }
    void finish(float* const* io, std::uint32_t frames, const Asks& a) noexcept SONORA_RT {
        width_.process(io, frames, a.width);
        cut_.process(io, frames, a.cut);
    }

private:
    modern::BandWidthStage width_;
    modern::HighCutStage cut_;
};

}  // namespace sonora::finisher
