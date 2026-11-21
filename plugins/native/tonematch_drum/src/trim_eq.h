// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's 4-band trim EQ after the network: matched-design
// sections (biquad.h, M. Vicanek's matched second-order filters, no
// cramping near Nyquist) run as trapezoidal SVFs with per-block coefficient
// ramps, so a moving gain never zippers. At 0 dB a section is exactly the
// input. Audio thread except prepare().
#pragma once

#include <cstdint>

#include "sonora/dsp/biquad.h"
#include "sonora/native/tonematch_drum.h"
#include "sonora/rt.h"

namespace sonora::native::tonematch_drum {

class TrimEq {
public:
    static constexpr int kBands = 4;

    void prepare(double rate) noexcept {
        rate_ = rate;
        for (int b = 0; b < kBands; ++b) jump(b, 0.0);
        reset();
    }
    void reset() noexcept {
        for (auto& s : state_) s.reset();
    }
    void target(int b, double gain_db, std::uint32_t frames) noexcept SONORA_RT {
        if (gain_db == gain_db_[b]) return;
        gain_db_[b] = gain_db;
        ramp_[b].ramp_to(coeffs(b, gain_db), frames);
    }
    void jump(int b, double gain_db) noexcept SONORA_RT {
        gain_db_[b] = gain_db;
        ramp_[b].set(coeffs(b, gain_db));
    }
    float tick(float x) noexcept SONORA_RT {
        double y = x;
        for (int b = 0; b < kBands; ++b) y = state_[b].tick(ramp_[b].next(), y);
        return static_cast<float>(y);
    }

    static dsp::FilterSpec spec(int b, double gain_db) noexcept {
        static constexpr dsp::Shape kShape[kBands] = {dsp::Shape::LowShelf, dsp::Shape::Peak, dsp::Shape::Peak,
                                                      dsp::Shape::HighShelf};
        static constexpr double kHz[kBands] = {kTrimLowHz, kTrimLowMidHz, kTrimHighMidHz, kTrimHighHz};
        static constexpr double kQ[kBands] = {0.7071067811865476, kTrimBellQ, kTrimBellQ, 0.7071067811865476};
        return dsp::FilterSpec{kShape[b], kHz[b], kQ[b], gain_db};
    }

private:
    dsp::SvfCoeffs coeffs(int b, double gain_db) const noexcept SONORA_RT {
        dsp::SvfCoeffs c = dsp::to_svf(dsp::design_matched(spec(b, gain_db), rate_));
        if (gain_db == 0.0) {
            c.m0 = 1.0;
            c.m1 = 0.0;
            c.m2 = 0.0;
        }
        return c;
    }

    double rate_ = 48000.0;
    double gain_db_[kBands] = {};
    dsp::SvfRamp ramp_[kBands];
    dsp::SvfState state_[kBands];
};

}  // namespace sonora::native::tonematch_drum
