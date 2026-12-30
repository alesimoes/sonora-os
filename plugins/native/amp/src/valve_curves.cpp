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
// The inverter's curve is in power-grid volts: +-256 V, 1/4 V cells, past
// what any of these pairs can swing.
constexpr double kInverterRangeV = 256.0;
constexpr std::uint32_t kCurrentPoints = 513;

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

namespace {

// The plates' swing on the composite load line for a drive of x at the grids.
double pair_swing(const PowerSpec& p, double x) {
    const double r = 0.25 * p.r_plate_to_plate;
    const double ga = held_grid(p.bias_v + x), gb = held_grid(p.bias_v - x);
    return root([&](double v) {
        const double ia = dsp::pentode_currents(p.device, ga, p.supply_v, p.supply_v - v).ip;
        const double ib = dsp::pentode_currents(p.device, gb, p.supply_v, p.supply_v + v).ip;
        return v - r * (ia - ib);
    }, -p.supply_v, p.supply_v);
}

}  // namespace

bool build_power_currents(const PowerSpec& p, PowerCurrents* out) {
    out->plate.assign(kCurrentPoints, 0.0);
    out->screen.assign(kCurrentPoints, 0.0);
    out->step = kPowerRangeV / (kCurrentPoints - 1);
    for (std::uint32_t i = 0; i < kCurrentPoints; ++i) {
        const double x = out->step * i, v = pair_swing(p, x);
        const auto a = dsp::pentode_currents(p.device, held_grid(p.bias_v + x), p.supply_v, p.supply_v - v);
        const auto b = dsp::pentode_currents(p.device, held_grid(p.bias_v - x), p.supply_v, p.supply_v + v);
        out->plate[i] = a.ip + b.ip;
        out->screen[i] = a.ig2 + b.ig2;
        if (!std::isfinite(out->plate[i]) || !std::isfinite(out->screen[i])) return false;
    }
    const double plate_rest = out->plate[0], screen_rest = out->screen[0];
    for (std::uint32_t i = 0; i < kCurrentPoints; ++i) {
        out->plate[i] -= plate_rest;
        out->screen[i] -= screen_rest;
    }
    return true;
}

namespace {

// The pair solved the other way round: for a cathode voltage the held side's
// current is known, the driven side carries the rest of the tail's, and its
// grid voltage follows. One root a side instead of three nested.
struct LongTail {
    const InverterSpec& s;
    double r_down, join, rest_ig;
    double side(double vgk, double r_plate, double vk) const {
        return root([&](double i) { return i - plate_current(vgk, s.supply_v - r_plate * i - vk); }, 0.0,
                    s.supply_v / r_plate);
    }
    double held(double vk) const { return side(join - vk, s.r_b, vk); }
    double driven(double vk) const { return vk / r_down - held(vk); }
    // The input that puts the cathodes at vk, and the plates' half difference
    // there (the driven one falls as the other rises).
    void at(double vk, double* u, double* out) const {
        const double b = held(vk), a = std::max(0.0, vk / r_down - b);
        const double vp = s.supply_v - s.r_a * a - vk;
        const double vgk = root([&](double v) { return plate_current(v, vp) - a; }, -40.0, 20.0);
        *u = vgk + s.r_source * (grid_current(vgk) - rest_ig) + vk - join;
        *out = 0.5 * (s.r_a * a - s.r_b * b);
    }
};

}  // namespace

bool build_inverter_curve(const InverterSpec& s, dsp::ValveCurve* out) {
    LongTail t{s, s.r_bias + s.r_tail, 0.0, 0.0};
    // At rest both grids sit at the join of the two tail resistors, which
    // moves only as slowly as the coupling capacitors do.
    const double rest = root([&](double total) {
        const double vk = total * t.r_down, vgk = -total * s.r_bias;
        return total - t.side(vgk, s.r_a, vk) - t.side(vgk, s.r_b, vk);
    }, 0.0, 2.0 * s.supply_v / t.r_down);
    t.join = rest * s.r_tail;
    t.rest_ig = grid_current(-rest * s.r_bias);
    const double vk_rest = rest * t.r_down;
    // From the driven side cut off to its grid 5 V past the cathode.
    const double lo = root([&](double vk) { return t.driven(vk); }, t.join, s.supply_v);
    const double hi = root([&](double vk) { return t.driven(vk) - t.side(5.0, s.r_a, vk); }, lo, s.supply_v);
    std::vector<double> in(kPoints), swing(kPoints);
    for (std::uint32_t i = 0; i < kPoints; ++i) {
        t.at(lo + (hi - lo) * i / (kPoints - 1), &in[i], &swing[i]);
        if (i > 0) in[i] = std::max(in[i], in[i - 1]);
    }
    double u0 = 0.0, u1 = 0.0, y0 = 0.0, y1 = 0.0, at_zero = 0.0, unused = 0.0;
    t.at(vk_rest - 0.01, &u0, &y0);
    t.at(vk_rest + 0.01, &u1, &y1);
    t.at(vk_rest, &unused, &at_zero);
    if (!(u1 > u0)) return false;
    const double gain = (y1 - y0) / (u1 - u0);
    if (!(gain > 1.0)) return false;
    const auto curve = [&](double x) {
        const double u = x / gain;
        const auto k = static_cast<std::size_t>(std::lower_bound(in.begin(), in.end(), u) - in.begin());
        if (k == 0) return swing.front() - at_zero;
        if (k >= in.size()) return swing.back() - at_zero;
        const double f = in[k] > in[k - 1] ? (u - in[k - 1]) / (in[k] - in[k - 1]) : 1.0;
        return swing[k - 1] + f * (swing[k] - swing[k - 1]) - at_zero;
    };
    // Rest is 0 exactly: the solved table's interpolation misses the resting
    // point by a little, and that step is heard on silence.
    const double at_rest = curve(0.0);
    return out->build([&](double x) { return curve(x) - at_rest; }, -kInverterRangeV, kInverterRangeV, kPoints);
}

bool build_power_curve(const PowerSpec& p, dsp::ValveCurve* out) {
    const auto plate = [&](double x) { return pair_swing(p, x); };
    const double at_zero = plate(0.0);
    return out->build([&](double x) { return plate(x) - at_zero; }, -kPowerRangeV, kPowerRangeV, kPoints);
}

}  // namespace sonora::native::amp
