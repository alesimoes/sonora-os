// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FET's static transfer curve (ADR-0272). The circuit (common/dsp/
// fet.h) has no closed form: the rectifier charges C22 through diodes, and
// the reduction at which the side chain's charge balances its leak is the
// root of a nonlinear loop. So the graph interpolates the circuit model's
// own settled reduction, one row per ratio button, measured by
// `native_response_match --fet-table` (a 1 kHz tone held for 6 s so the
// release network's second stage has settled, 48 kHz, eco quality, default
// attack and release, input 0 dB), the level into the divider from -60 to
// 0 dB in 3 dB steps. It is data from our own circuit model and never from
// any other product. Linear interpolation of a curve whose second
// difference stays under about 1.1 dB per step costs under 0.15 dB; above
// 0 dB (the input control raises the level into the divider) the last slope
// continues, which the test checks against the processor at +8 dB input.
//
// native_response_match holds the table to the processor at other levels
// (0.5 dB). KNOWN LIMIT: the table is at the default release (250 ms). The
// settled reduction moves with the release control, because the rectifier's
// charge balances the leak that control sets: measured on button 1 about
// -0.9 dB of reduction at 60 ms and +1.3 dB at 1150 ms, on button 0 up to
// +2.2 dB at 1150 ms, button 3 under 0.4 dB; the attack control moves it
// under 0.15 dB. The graph does not follow the release control yet; the
// test pins the size of the limit. A change of the circuit that moves the
// sound moves the test, and the table is then regenerated, in a commit that
// says why.
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/native/fet.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace fet;

constexpr int kLevels = 21;
constexpr double kLevelMin = -60.0, kLevelStep = 3.0;
// Reduction in dB, by button (4, 8, 12, 20, all in) and level into the divider.
constexpr double kReduction[5][kLevels] = {
    {0.000, 0.000, 0.000, 0.001, 0.001, 0.003, 0.006, 0.011, 0.023, 0.046, 0.093, 0.193, 0.408, 0.865, 1.730, 3.059, 4.748, 6.659, 8.695, 10.791, 12.910},
    {0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.001, 0.005, 0.029, 0.302, 1.662, 3.821, 6.230, 8.720, 11.228, 13.720},
    {0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.011, 0.754, 3.026, 5.621, 8.289, 10.968, 13.630},
    {0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.000, 0.200, 2.621, 5.406, 8.235, 11.068},
    {0.001, 0.002, 0.005, 0.010, 0.020, 0.040, 0.084, 0.179, 0.398, 0.901, 1.880, 3.356, 5.174, 7.185, 9.296, 11.449, 13.611, 15.759, 17.879, 19.961, 21.999},
};

// The reduction at `x` dB into the divider on button `button`.
double reduction_db(int button, double x) noexcept {
    const double u = (x - kLevelMin) / kLevelStep;
    const double* r = kReduction[button];
    if (u <= 0.0) return r[0];
    if (u >= kLevels - 1) {
        // The last slope continues above 0 dB.
        return r[kLevels - 1] + (u - (kLevels - 1)) * (r[kLevels - 1] - r[kLevels - 2]);
    }
    const int i = static_cast<int>(u);
    const double t = u - i;
    return r[i] + t * (r[i + 1] - r[i]);
}

class FetResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        // The switch position is smoothed over 20 ms: between two buttons the
        // reduction is the blend of theirs, as the circuit's tap is.
        const double pos = dsp::clamp(static_cast<double>(p.get(kRatio, 0.0f)), 0.0, 4.0);
        const int b0 = static_cast<int>(pos) < 4 ? static_cast<int>(pos) : 3;
        const double t = pos - b0;
        const double input = p.get(kInput, 0.0f), output = p.get(kOutput, 0.0f);
        const double mix = p.get(kMix, 100.0f) * 0.01;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double x = in_db[i] + input;
            const double red = (1.0 - t) * reduction_db(b0, x) + t * reduction_db(b0 + 1, x);
            out_db[i] = static_cast<float>(in_db[i] + mixed_db(input + output - red, mix));
        }
    }
};

const FetResponse kModel;

}  // namespace

const ResponseModel* fet_response() noexcept { return &kModel; }

}  // namespace sonora::native
