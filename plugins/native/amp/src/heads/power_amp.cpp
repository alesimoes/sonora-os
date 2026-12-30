// SPDX-License-Identifier: GPL-3.0-or-later
#include "power_amp.h"

#include <algorithm>

#include "cab_load.h"
#include "sonora/dsp/math.h"

namespace sonora::native::amp {

namespace {

constexpr double kPlateVolts = 300.0;  // the level the voicings are fitted at
constexpr double kIronLowHz = 30.0, kIronHighHz = 9e3;
constexpr double kButterworth = 0.7071067811865476;
// Estimated (ADR-0417 amendment 6): the screens' node behind the choke, how
// far the bias can be pushed (as a share of itself), the core's drop at its
// knee (share of the full swing), the output resistance with the loop open
// over the speaker's nominal, the clip detector and what is left of Presence
// and Depth with the loop open.
constexpr double kScreenSeconds = 0.002;
constexpr double kShiftShare = 0.6;
constexpr double kCoreDrop = 0.1;
constexpr double kOpenOhms = 2.0;
constexpr double kOpenSeconds = 0.005;
constexpr double kLoopedBelow = 1.5;  // output_ohms: a head with a feedback loop

double pole(double hz, double rate) noexcept { return std::exp(-dsp::kTwoPi * hz / rate); }
double step_of(double seconds, double rate) noexcept { return 1.0 - std::exp(-1.0 / (seconds * rate)); }

// What a source of the load's own nominal resistance delivers into it, dB
// against 400 Hz.
double on_speaker_db(const dsp::SpeakerLoad& load, double output_ohms, double hz) noexcept {
    const double ro = output_ohms * load.nominal_ohms.v;
    const auto share = [&](double f) {
        const double z = cab::load_ohms(load, f);
        return z / (z + ro);
    };
    return dsp::gain_to_db(share(hz) / share(400.0));
}

// Linear in a table that starts at 0 and holds its last value.
double lookup(const std::vector<double>& t, double at) noexcept SONORA_RT {
    const auto last = static_cast<std::uint32_t>(t.size() - 1);
    if (!(at < last)) return t[last];
    const auto i = static_cast<std::uint32_t>(at);
    return t[i] + (at - i) * (t[i + 1] - t[i]);
}

}  // namespace

// Not real-time. One load line, or kSlices of them as the bias moves colder.
bool PowerAmp::build_tables(const CascadeChannel& v) {
    const CascadePower& q = v.parts;
    has_inverter_ = q.on && q.inverter.supply_v > 0.0;
    if (has_inverter_ && !build_inverter_curve(q.inverter, &inverter_)) return false;
    bias_v_ = v.power.bias_v;
    supply_v_ = v.power.supply_v;
    const bool moves = q.on && (q.coupling_f > 0.0 || q.cathode_ohms > 0.0);
    slices_ = moves ? kSlices : 1;
    shift_max_ = kShiftShare * std::fabs(bias_v_);
    inv_shift_ = shift_max_ > 0.0 && slices_ > 1 ? (slices_ - 1) / shift_max_ : 0.0;
    for (std::uint32_t k = 0; k < slices_; ++k) {
        PowerSpec p = v.power;
        if (k > 0) p.bias_v -= shift_max_ * k / (slices_ - 1);
        if (!build_power_curve(p, &pair_[k])) return false;
    }
    if (!q.on) return true;
    if (!build_power_currents(v.power, &currents_)) return false;
    // Each valve conducts half the time: the table's end is twice its mean.
    const double most = 0.5 * currents_.screen.back();
    screen_scale_ = most > 0.0 ? q.screen_full_a / most : 0.0;
    const double plate_most = 0.5 * currents_.plate.back();
    cathode_scale_ = plate_most > 0.0 ? q.cathode_full_a / plate_most : 0.0;
    return true;
}

void PowerAmp::design_speaker(const CascadeChannel& v, const dsp::SpeakerLoad& load, double top_rate) {
    const auto fixed = [top_rate](dsp::Shape shape, double hz, double q, double db) {
        return dsp::SvfState::derive(matched(shape, hz, q, db, top_rate));
    };
    const bool loaded = load.r_coil.v > 0.0;
    const double res = load.resonance_hz.v > 0.0 ? load.resonance_hz.v : 100.0;
    const auto on = [&](double ohms, double hz) { return loaded ? on_speaker_db(load, ohms, hz) : 0.0; };
    const double closed_res = on(v.output_ohms, res), closed_coil = on(v.output_ohms, 6000.0);
    resonance_ = fixed(dsp::Shape::Peak, res, 1.0, closed_res);
    coil_ = fixed(dsp::Shape::HighShelf, 2500.0, kButterworth, closed_coil);
    looped_ = v.parts.on && loaded && v.output_ohms < kLoopedBelow;
    if (!looped_) return;
    // What the open loop adds over the closed one.
    resonance_open_ = fixed(dsp::Shape::Peak, res, 1.0, on(kOpenOhms, res) - closed_res);
    coil_open_ = fixed(dsp::Shape::HighShelf, 2500.0, kButterworth, on(kOpenOhms, 6000.0) - closed_coil);
}

void PowerAmp::design_parts(const CascadePower& q, double top_rate) noexcept {
    pairs_ = q.pairs > 0.0 ? q.pairs : 1.0;
    charge_step_ = charge_leak_ = 0.0;
    if (q.on && q.coupling_f > 0.0 && q.grid_r > 0.0) {
        // 0.95: the share of the excess the held grid takes (valve_curves.cpp).
        charge_step_ = 0.95 * step_of(q.grid_r * q.coupling_f, top_rate);
        charge_leak_ = std::exp(-1.0 / (q.leak_ohms * q.coupling_f * top_rate));
    }
    cathode_ohms_ = q.on ? q.cathode_ohms : 0.0;
    cathode_step_ = cathode_ohms_ > 0.0 ? step_of(q.cathode_ohms * q.cathode_f, top_rate) : 0.0;
    rail_ohms_ = q.on ? q.rail_ohms : 0.0;
    screen_ohms_ = q.on ? q.screen_ohms : 0.0;
    rail_step_ = rail_ohms_ > 0.0 ? step_of(rail_ohms_ * q.reservoir_f, top_rate) : 0.0;
    screen_step_ = step_of(kScreenSeconds, top_rate);
    open_step_ = step_of(kOpenSeconds, top_rate);
}

bool PowerAmp::prepare(const CascadeChannel& v, const dsp::SpeakerLoad& load, double top_rate) {
    if (!build_tables(v)) return false;
    design_speaker(v, load, top_rate);
    design_parts(v.parts, top_rate);
    const CascadePower& q = v.parts;
    // The primary's corner against the valves' and the load's resistance in
    // parallel; the loop's low output resistance is what brings it down.
    double low_hz = kIronLowHz;
    if (q.on && q.primary_h > 0.0) {
        const double raa = v.power.r_plate_to_plate / pairs_;
        low_hz = raa * v.output_ohms / (1.0 + v.output_ohms) / (dsp::kTwoPi * q.primary_h);
    }
    s_ = State{};
    s_.iron_low.a = pole(low_hz, top_rate);
    s_.iron_high.a = pole(kIronHighHz, top_rate);
    // The most the pair swings, and the drive past which it gains under a
    // fifth of what it does at rest: the clip.
    const double full = pair_[0].eval(pair_[0].hi());
    clip_v_ = pair_[0].hi();
    const double rest_slope = pair_[0].slope(0.0);
    for (double x = 1.0; x < pair_[0].hi(); x += 1.0)
        if (pair_[0].slope(x) < 0.2 * rest_slope) {
            clip_v_ = x;
            break;
        }
    // The flux is the iron's low-passed swing: 1 at a full sine of
    // saturation_hz.
    core_drop_ = core_gain_ = 0.0;
    if (q.on && q.saturation_hz > 0.0 && full > 0.0) {
        core_gain_ = q.saturation_hz / (low_hz * full);
        core_drop_ = kCoreDrop * full;
    }
    reset();
    return true;
}

void PowerAmp::reset() noexcept SONORA_RT {
    const double low = s_.iron_low.a, high = s_.iron_high.a;
    s_ = State{};
    s_.iron_low.a = low;
    s_.iron_high.a = high;
    open_ = 0.0;
    s_.F1[0] = pair_[0].antiderivative(0.0);
    s_.F1[1] = pair_[slices_ > 1 ? 1 : 0].antiderivative(0.0);
    inverter_.reset();
}

// The load line between the two bias slices round `shift`, with first-order
// antiderivative anti-aliasing (adaa.h) along the drive.
double PowerAmp::pair(double y, double shift) noexcept SONORA_RT {
    std::uint32_t i = 0;
    double t = 0.0;
    if (slices_ > 1) {
        const double at = dsp::clamp(shift * inv_shift_, 0.0, static_cast<double>(slices_ - 1));
        i = std::min(static_cast<std::uint32_t>(at), slices_ - 2);
        t = at - i;
    }
    const dsp::ValveCurve& lo = pair_[i];
    const dsp::ValveCurve& hi = pair_[slices_ > 1 ? i + 1 : 0];
    if (i != s_.slice) {
        s_.slice = i;
        s_.F1[0] = lo.antiderivative(s_.y1);
        s_.F1[1] = hi.antiderivative(s_.y1);
    }
    const double a = lo.antiderivative(y), b = hi.antiderivative(y), step = y - s_.y1;
    double out;
    if (std::fabs(step) > dsp::ValveCurve::kMinStep) {
        out = ((1.0 - t) * (a - s_.F1[0]) + t * (b - s_.F1[1])) / step;
    } else {
        const double mid = 0.5 * (y + s_.y1);
        out = (1.0 - t) * lo.eval(mid) + t * hi.eval(mid);
    }
    s_.y1 = y;
    s_.F1[0] = a;
    s_.F1[1] = b;
    return out;
}

// The rail and the screens follow what the valves draw over rest.
void PowerAmp::supply(double drive) noexcept SONORA_RT {
    const double at = std::fabs(drive) / currents_.step;
    const double plate = lookup(currents_.plate, at), screen = screen_scale_ * lookup(currents_.screen, at);
    if (rail_step_ > 0.0) s_.rail_v += rail_step_ * (rail_ohms_ * pairs_ * (plate + screen) - s_.rail_v);
    // A resistor a valve: the pair's mean.
    s_.screen_v += screen_step_ * (screen_ohms_ * 0.5 * screen - s_.screen_v);
    if (cathode_step_ > 0.0)
        s_.cathode_v += cathode_step_ * (cathode_ohms_ * pairs_ * cathode_scale_ * plate - s_.cathode_v);
}

double PowerAmp::output(double x) noexcept SONORA_RT {
    const double shift = 0.5 * (s_.charge_a + s_.charge_b) + s_.cathode_v;
    const double offset = 0.5 * (s_.charge_a - s_.charge_b);
    if (charge_step_ > 0.0) {
        // What each grid takes above the cathode charges its capacitor.
        const double over_a = x - s_.charge_a + bias_v_ - s_.cathode_v;
        const double over_b = -x - s_.charge_b + bias_v_ - s_.cathode_v;
        s_.charge_a = s_.charge_a * charge_leak_ + charge_step_ * std::max(0.0, over_a);
        s_.charge_b = s_.charge_b * charge_leak_ + charge_step_ * std::max(0.0, over_b);
    }
    const double drop = sag_ * (std::max(0.0, s_.rail_v) + std::max(0.0, s_.screen_v));
    const double ratio = dsp::clamp(1.0 - drop / supply_v_, 0.6, 1.0);
    const double drive = (x - offset) / ratio;
    double v = ratio * pair(drive, shift);
    if (!currents_.plate.empty()) supply(drive);
    if (looped_) {
        const double over = dsp::clamp(std::fabs(drive) / clip_v_ - 1.0, 0.0, 1.0);
        s_.open += open_step_ * (over - s_.open);
        open_ = s_.open;
    }
    const double flux = s_.iron_low.low(v);
    v -= flux;
    if (core_drop_ > 0.0) {
        const double f = dsp::clamp(flux * core_gain_, -1.25, 1.25);
        const double f2 = f * f;
        v -= core_drop_ * f * f2 * f2 * f2;
    }
    v = s_.iron_high.low(v) / kPlateVolts;
    v = s_.coil.tick(coil_, s_.resonance.tick(resonance_, v));
    if (looped_) {
        const double open = s_.coil_open.tick(coil_open_, s_.resonance_open.tick(resonance_open_, v));
        v += open_ * (open - v);
    }
    return v;
}

void PowerAmp::copy_state(const PowerAmp& from) noexcept SONORA_RT {
    s_ = from.s_;
    open_ = from.open_;
    sag_ = from.sag_;
    inverter_.copy_state(from.inverter_);
}

}  // namespace sonora::native::amp
