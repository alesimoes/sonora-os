// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reverb's energy decay as the editor draws it (ADR-0272, slice D): the
// level of the tail over time after an impulse, in dB relative to the tail's
// first instant, left in curve 0 and curve 1 (the two channels decay alike:
// width moves the image, not the time).
//
// The tail starts when the pre-delay ends (the floor before it) and falls by
// the reverberation time in each of three bands, as the processor's decay
// filters do (Jot and Chaigne, AES 1991): T60 = Decay below Low crossover
// times Low decay, Decay between the crossovers, Decay times High decay
// above High crossover. The curve is the energy of the three bands summed,
// each weighted by its width in octaves (a programme's energy, not an
// impulse's, falls evenly on the log axis), so with the ratios at 1 it is a
// straight line reaching -60 dB at T60, and a longer low band shows as a
// bend into a slower late decay. Freeze holds the tail flat.
//
// What it leaves out, and says so: the level of the tail (the FDN's gain
// is a gain, the editor draws the decay's shape; the delay's graph shows
// levels because its echoes are exact) and the early build-up of echo
// density, which the pre-delay, size and diffusion shape but no single
// number stands for. The test compares it with the T30 the harness measures
// in each octave band and with the broadband backward integral.
#include <algorithm>
#include <cmath>

#include "sonora/native/reverb.h"

namespace sonora::native {

namespace {

using namespace reverb;

constexpr double kLowestHz = 20.0, kHighestHz = 20000.0;

class ReverbResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Decay; }

    void decay(const ParamSnapshot& p, int channel, float* db, std::uint32_t n) const noexcept override {
        (void)channel;
        if (n < 2) {
            for (std::uint32_t i = 0; i < n; ++i) db[i] = kDecayFloorDb;
            return;
        }
        const double t60 = std::fmax(0.05, p.get(kDecay, 2.0f));
        const double low_hz = std::clamp(double(p.get(kLowFreq, 250.0f)), kLowestHz, kHighestHz);
        const double high_hz = std::clamp(double(p.get(kHighFreq, 5000.0f)), low_hz, kHighestHz);
        const double t[3] = {t60 * std::fmax(0.05, p.get(kLowRatio, 1.0f)), t60,
                             t60 * std::fmax(0.05, p.get(kHighRatio, 0.5f))};
        const double octaves[3] = {std::log2(low_hz / kLowestHz), std::log2(high_hz / low_hz), std::log2(kHighestHz / high_hz)};
        const double total = octaves[0] + octaves[1] + octaves[2];
        const double pre = std::clamp(double(p.get(kPredelay, 10.0f)), 0.0, kMaxPredelayMs) * 1e-3;
        const bool freeze = p.get(kFreeze, 0.0f) >= 0.5f;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double time = double(i) / double(n - 1) * kDecaySeconds;
            if (time < pre) {
                db[i] = kDecayFloorDb;
                continue;
            }
            if (freeze || !(total > 0.0)) {
                db[i] = 0.0f;
                continue;
            }
            double energy = 0.0;
            for (int b = 0; b < 3; ++b) energy += octaves[b] / total * std::pow(10.0, -6.0 * (time - pre) / t[b]);
            db[i] = static_cast<float>(std::fmax(double(kDecayFloorDb), 10.0 * std::log10(std::fmax(1e-12, energy))));
        }
    }
};

const ReverbResponse kModel;

}  // namespace

const ResponseModel* reverb_response() noexcept { return &kModel; }

}  // namespace sonora::native
