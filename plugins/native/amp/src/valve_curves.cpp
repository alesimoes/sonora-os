// SPDX-License-Identifier: GPL-3.0-or-later
#include "valve_curves.h"

#include <algorithm>
#include <cmath>

#include "sonora/dsp/triode.h"

namespace sonora::native::amp {

namespace {

// Past +-8 V a high-mu triode's grid is far into cut-off or held by its own
// current, and the curve's end values stand. 2048 cells of 1/128 V: the
// piecewise-linear table is within about 1e-4 V of a curve that swings 100.
constexpr double kTriodeRangeV = 8.0;
// The power grids: 1/8 V cells, past every bias in the table three times over.
constexpr double kPowerRangeV = 128.0;
constexpr std::uint32_t kPoints = 2049;
constexpr int kBisections = 36;  // under 1e-7 V of the widest bracket

// The root of a function that rises through zero in [lo, hi].
template <class F>
double root(F&& f, double lo, double hi) {
    for (int k = 0; k < kBisections; ++k) {
        const double mid = 0.5 * (lo + hi);
        if (f(mid) > 0.0) hi = mid;
        else lo = mid;
    }
    return 0.5 * (lo + hi);
}

double plate_current(double vgk, double vpk) {
    const dsp::TriodeDevice device;
    return std::max(0.0, dsp::triode_currents(dsp::TriodeLaw::Dempwolf, device, vgk, vpk).ip);
}

double grid_current(double vgk) {
    const dsp::TriodeDevice device;
    return dsp::triode_currents(dsp::TriodeLaw::Dempwolf, device, vgk, 100.0).ig;  // vpk does not enter
}

// The power grids conduct above the cathode: a driver behind its own
// resistance moves them about a twentieth as far there. The knee is 2 V wide.
double held_grid(double v) {
    constexpr double kKnee = 2.0;
    const double x = v / kKnee;
    const double soft = x > 30.0 ? x : std::log1p(std::exp(x));
    return v - 0.95 * kKnee * soft;
}

}  // namespace

bool build_triode_curve(const StageSpec& s, dsp::ValveCurve* out, double* rest_cathode_v) {
    // Cathode free: at rest, and for a stage without the bypass capacitor.
    const auto free_cathode = [&s](double vg) {
        return root([&](double i) {
            return i - plate_current(vg - s.r_cathode * i, s.supply_v - (s.r_plate + s.r_cathode) * i);
        }, 0.0, s.supply_v / (s.r_plate + s.r_cathode));
    };
    const double rest_a = free_cathode(0.0);
    const double vk = s.r_cathode * rest_a;
    if (rest_cathode_v) *rest_cathode_v = vk;
    const auto held_cathode = [&s, vk](double vg) {
        return root([&](double i) { return i - plate_current(vg - vk, s.supply_v - s.r_plate * i - vk); }, 0.0,
                    s.supply_v / s.r_plate);
    };
    const double rest_ig = grid_current(-vk);
    const auto grid = [&](double x) {
        // Below -2 V there is no grid current to speak of.
        if (!(s.r_source > 0.0) || x < -2.0) return x;
        return root([&](double v) { return v + s.r_source * (grid_current(v - vk) - rest_ig) - x; },
                    std::min(x, 0.0), std::max(x, 0.0));
    };
    const auto current = [&](double x) { return s.bypassed ? held_cathode(grid(x)) : free_cathode(grid(x)); };
    const double at_zero = current(0.0);
    if (!(at_zero > 0.0)) return false;
    return out->build([&](double x) { return -s.r_plate * (current(x) - at_zero); }, -kTriodeRangeV, kTriodeRangeV,
                      kPoints);
}

bool build_power_curve(const PowerSpec& p, dsp::ValveCurve* out) {
    const double r = 0.25 * p.r_plate_to_plate;
    const auto plate = [&](double x) {
        const double ga = held_grid(p.bias_v + x), gb = held_grid(p.bias_v - x);
        return root([&](double v) {
            const double ia = dsp::pentode_currents(p.device, ga, p.supply_v, p.supply_v - v).ip;
            const double ib = dsp::pentode_currents(p.device, gb, p.supply_v, p.supply_v + v).ip;
            return v - r * (ia - ib);
        }, -p.supply_v, p.supply_v);
    };
    const double at_zero = plate(0.0);
    return out->build([&](double x) { return plate(x) - at_zero; }, -kPowerRangeV, kPowerRangeV, kPoints);
}

}  // namespace sonora::native::amp
