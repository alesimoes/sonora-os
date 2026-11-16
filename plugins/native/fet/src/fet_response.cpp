// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FET's static transfer curve (ADR-0272). The circuit (common/dsp/
// fet.h) has no closed form: the rectifier charges C22 through diodes, and
// the reduction at which the side chain's charge balances its leak is the
// root of a nonlinear loop. The graph therefore draws a soft-knee gain
// computer (Giannoulis et al. 2012, eq. 4, common/dsp/dynamics.h) per ratio
// button, whose threshold, slope and knee were fitted to the circuit model's
// own settled reduction at the default attack and release (a constant-level
// key, 1 kHz, 48 kHz, standard quality): never to any other product. The
// fit is held by native_response_match, which measures the processor and
// compares, so a change of the circuit that moves the sound moves the test.
// The settled reduction depends weakly on the attack and release (the
// rectifier's charge against the leak): the test reports the difference at
// the two extremes of each.
#include <cmath>

#include "sonora/dsp/dynamics.h"
#include "sonora/dsp/math.h"
#include "sonora/native/fet.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace fet;

// Per button 4, 8, 12, 20, all: the level into the divider (dBFS at the
// input control's output) where the reduction starts, the slope the
// reduction settles to, and the knee.
struct Law {
    double thr_db, ratio, knee_db;
};
constexpr Law kLaws[5] = {
    {-30.0, 4.0, 12.0}, {-30.0, 8.0, 12.0}, {-30.0, 12.0, 12.0}, {-30.0, 20.0, 12.0}, {-40.0, 4.0, 12.0},
};

class FetResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        // The switch position is smoothed over 20 ms: between two buttons the
        // law is the blend of their parameters, as the circuit's tap is.
        const double pos = dsp::clamp(static_cast<double>(p.get(kRatio, 0.0f)), 0.0, 4.0);
        const int i0 = static_cast<int>(pos) < 4 ? static_cast<int>(pos) : 3;
        const double t = pos - i0;
        const Law& a = kLaws[i0];
        const Law& b = kLaws[i0 + 1];
        const double thr = a.thr_db + t * (b.thr_db - a.thr_db);
        const double ratio = std::exp(std::log(a.ratio) + t * (std::log(b.ratio) - std::log(a.ratio)));
        const double knee = a.knee_db + t * (b.knee_db - a.knee_db);
        const double input = p.get(kInput, 0.0f), output = p.get(kOutput, 0.0f);
        const double mix = p.get(kMix, 100.0f) * 0.01;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double x = in_db[i] + input;
            const double red = x - dsp::compressor_curve_db(x, thr, ratio, knee);
            out_db[i] = static_cast<float>(in_db[i] + mixed_db(input + output - red, mix));
        }
    }
};

const FetResponse kModel;

}  // namespace

const ResponseModel* fet_response() noexcept { return &kModel; }

}  // namespace sonora::native
