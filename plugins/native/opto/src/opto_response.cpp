// SPDX-License-Identifier: GPL-3.0-or-later
//
// The opto's static transfer curve (ADR-0272), from the circuit equations
// of common/dsp/opto.h and no simulation: at a steady 1 kHz tone the cell
// settles where the carriers the panel's average light holds
// (OptoCell::steady_carriers) are the carriers the attenuator's own
// feedback needs, a one-variable fixed point found by bisection. The tap
// share falls as the cell conducts (compress mode: the tap sits across the
// cell), so the carriers are the root of a decreasing function and the root
// is unique.
//
// The side chain at 1 kHz is the C6 high-pass and the pre-emphasis
// (OptoChannel::sidechain_analog_mag) times the flat gain; the panel's light
// is averaged over a half cycle of the tone (the cell's inertia is
// milliseconds), the swing limit applying to each instant. The axis is the
// tone's peak level; the graph does not depend on the attack, which the
// cell's own dynamics set. No drag handles: the controls are not points on
// the curve.
#include <cmath>

#include "sonora/dsp/math.h"
#include "sonora/dsp/opto.h"
#include "sonora/native/opto.h"
#include "sonora/native/response_dynamics.h"

namespace sonora::native {

namespace {

using namespace opto;

constexpr double kToneHz = 1000.0;
constexpr int kLightSteps = 16;
constexpr int kBisections = 44;

// The reduction in dB (>= 0) at a tone of `level_db` dBFS peak.
double steady_reduction_db(const dsp::OptoCircuit& c, const dsp::OptoCellParams& cp, const dsp::OptoCell& cell,
                           double sc_gain, double limit, double level_db) noexcept {
    const double volts = c.full_scale_v * dsp::db_to_gain(level_db);
    // The mean light over a quarter cycle, with the swing bound, for a grid
    // whose peak would be `grid_pk`.
    const auto mean_generation = [&](double grid_pk) {
        double sum = 0.0;
        for (int k = 0; k < kLightSteps; ++k) {
            const double s = std::sin((k + 0.5) * (1.5707963267948966 / kLightSteps));
            const double v = grid_pk * s;
            sum += cell.light(v > c.drive_limit_v ? c.drive_limit_v : v);
        }
        return cp.el_gain * sum / kLightSteps;
    };
    const auto tap_at = [&](double n, double& g) {
        double tap;
        dsp::OptoChannel::divider(c, limit, cp.dark_conductance + cp.unit_conductance * n, cp.dark_conductance, g, tap);
        return tap;
    };
    double lo = 0.0, hi = dsp::OptoCell::steady_carriers(cp.el_gain, cp);
    for (int i = 0; i < kBisections; ++i) {
        const double mid = 0.5 * (lo + hi);
        double g;
        const double tap = tap_at(mid, g);
        const double held = dsp::OptoCell::steady_carriers(mean_generation(volts * tap * sc_gain), cp);
        // The carriers the loop holds against the ones assumed.
        if (held > mid) lo = mid;
        else hi = mid;
    }
    double g;
    tap_at(0.5 * (lo + hi), g);
    return g > 1e-9 ? -20.0 * std::log10(g) : 180.0;
}

class OptoResponse final : public ResponseModel {
public:
    ResponseKind kind() const noexcept override { return ResponseKind::Transfer; }

    void transfer(const ParamSnapshot& p, const float* in_db, float* out_db, std::uint32_t n) const noexcept override {
        const dsp::OptoCircuit c;
        const dsp::OptoCellParams cp;
        dsp::OptoCell cell;
        cell.prepare(48000.0, cp);
        const double share = dsp::peak_reduction_share(p.get(kPeakReduction, 70.0f) * 0.01);
        const double r37 = p.get(kEmphasis, 0.0f) * 0.01 * c.r37_max;
        // R2 / (R30 + R2) x the amplifier x the wiper's share, at the tone.
        const double sc_gain = c.r2 / (c.r30 + c.r2) * c.amp_gain * share *
                               dsp::OptoChannel::sidechain_analog_mag(c, r37, kToneHz);
        const double limit = dsp::clamp(static_cast<double>(p.get(kMode, 0.0f)), 0.0, 1.0);
        const double gain = p.get(kGain, 0.0f), mix = p.get(kMix, 100.0f) * 0.01;
        for (std::uint32_t i = 0; i < n; ++i) {
            const double red = steady_reduction_db(c, cp, cell, sc_gain, limit, in_db[i]);
            out_db[i] = static_cast<float>(in_db[i] + mixed_db(gain - red, mix));
        }
    }
};

const OptoResponse kModel;

}  // namespace

const ResponseModel* opto_response() noexcept { return &kModel; }

}  // namespace sonora::native
