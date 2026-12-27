// SPDX-License-Identifier: GPL-3.0-or-later
#include "cab_cuts.h"

#include <cmath>

namespace sonora::native::cab {

namespace {
constexpr double kFadeSeconds = 0.010;
}

void CabCuts::prepare(double sample_rate) noexcept {
    rate_ = sample_rate;
    low_ = Cut{};
    high_ = Cut{};
    high_.shape = dsp::Shape::LowPass;
    const auto fade = static_cast<std::uint32_t>(std::lround(kFadeSeconds * sample_rate));
    low_.amount.set_ramp_samples(fade);
    high_.amount.set_ramp_samples(fade);
}

void CabCuts::reset() noexcept SONORA_RT {
    for (Cut* c : {&low_, &high_})
        for (auto& s : c->state) s.reset();
}

void CabCuts::set(double low_hz, double high_hz, std::uint32_t samples) noexcept SONORA_RT {
    // A hair inside the end stops: a log taper does not land on them exactly.
    low_.set(low_hz > kLowOffHz * 1.001, low_hz, rate_, samples);
    high_.set(high_hz < kHighOffHz * 0.999, high_hz, rate_, samples);
}

void CabCuts::Cut::set(bool want, double to_hz, double rate, std::uint32_t samples) noexcept SONORA_RT {
    if (want) {
        const bool idle = !live();
        if (idle)
            for (auto& s : state) s.reset();
        if (idle || to_hz != hz) {
            const dsp::FilterSpec spec = {shape, to_hz, 0.7071067811865476, 0.0};
            ramp.ramp_to(dsp::to_svf(dsp::design_matched(spec, rate)), idle ? 0 : samples);
            hz = to_hz;
        }
    }
    if (samples == 0) amount.reset(want ? 1.0 : 0.0);
    else if (want != on) amount.set_target(want ? 1.0 : 0.0);
    on = want;
}

void CabCuts::Cut::process(float* const* io, std::uint32_t channels, std::uint32_t offset,
                           std::uint32_t frames) noexcept SONORA_RT {
    for (std::uint32_t i = offset; i < offset + frames; ++i) {
        const auto& d = ramp.next();
        const double a = amount.next();
        for (std::uint32_t c = 0; c < channels; ++c) {
            const double x = io[c][i];
            io[c][i] = static_cast<float>(x + a * (state[c].tick(d, x) - x));
        }
    }
}

void CabCuts::process(float* const* io, std::uint32_t channels, std::uint32_t offset,
                      std::uint32_t frames) noexcept SONORA_RT {
    if (low_.live()) low_.process(io, channels, offset, frames);
    if (high_.live()) high_.process(io, channels, offset, frames);
}

}  // namespace sonora::native::cab
