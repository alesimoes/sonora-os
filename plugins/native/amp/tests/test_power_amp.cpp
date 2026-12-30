// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cascade's power end (power_amp.h), part by part: what each moves and
// which way, against the same amplifier without it.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "heads/power_amp.h"
#include "heads/voicing.h"
#include "sonora/dsp/math.h"

namespace {

using namespace sonora;
using namespace sonora::native::amp;

constexpr double kRate = 192000.0;
int failures = 0;

void check(bool ok, const char* what, double value) {
    std::printf("%s %-58s %+9.3f\n", ok ? "ok  " : "FAIL", what, value);
    failures += !ok;
}

// A bare 100 W pair with no parts but the ones a test turns on.
CascadeChannel bare() {
    CascadeChannel v;
    v.power = voicing::beam_tetrodes();
    v.parts.on = true;
    v.parts.pairs = 2.0;
    return v;
}

struct Amp {
    PowerAmp p;
    std::uint64_t n = 0;
    explicit Amp(const CascadeChannel& v) {
        if (!p.prepare(v, {}, kRate)) check(false, "prepare", 0.0);
    }
    // The RMS out of a sine of `volts` at `hz` over `seconds`, the last
    // `measured` seconds of it.
    double play(double volts, double hz, double seconds, double measured) {
        const auto all = static_cast<std::uint64_t>(seconds * kRate);
        const auto from = all - static_cast<std::uint64_t>(measured * kRate);
        double e = 0.0;
        for (std::uint64_t i = 0; i < all; ++i, ++n) {
            const double y = p.output(volts * std::sin(dsp::kTwoPi * hz * static_cast<double>(n) / kRate));
            if (i >= from) e += y * y;
        }
        return std::sqrt(e / static_cast<double>(all - from));
    }
};

void inverter() {
    dsp::ValveCurve c;
    if (!build_inverter_curve({400.0}, &c)) return check(false, "inverter solves", 0.0);
    check(std::fabs(c.slope(0.0) - 1.0) < 0.02, "inverter: unit gain at small signal", c.slope(0.0));
    const double up = c.eval(250.0), down = c.eval(-250.0);
    check(up > 20.0 && up < 220.0 && down < -20.0 && down > -220.0, "inverter: limits on both sides, V", up);
    check(std::fabs(up + down) > 2.0, "inverter: not the same on both sides, V", up + down);
}

// A quiet tone 2 ms after a burst far past the clip, against the same tone
// long after it.
void blocking() {
    const auto recovered = [](double farads) {
        CascadeChannel v = bare();
        v.parts.coupling_f = farads;
        v.parts.grid_r = 46e3;
        v.parts.leak_ohms = 220e3;
        Amp a(v);
        a.play(300.0, 1000.0, 0.05, 0.01);
        const double soon = a.play(3.0, 1000.0, 0.004, 0.002);
        const double late = a.play(3.0, 1000.0, 0.3, 0.002);
        return dsp::gain_to_db(soon / late);
    };
    const double without = recovered(0.0), with = recovered(47e-9);
    // Against the same amplifier without it: the transformer's own recovery is
    // in both.
    check(with - without < -1.0, "blocking: quiet tone after a burst is held down, dB", with - without);
}

void supply_sag() {
    const auto loud = [](double percent) {
        CascadeChannel v = bare();
        v.parts.rail_ohms = 150.0;
        v.parts.reservoir_f = 100e-6;
        v.parts.screen_ohms = 1e3;
        v.parts.screen_full_a = 0.012;
        Amp a(v);
        a.p.set_sag(percent);
        return a.play(200.0, 1000.0, 0.2, 0.02);
    };
    const double stiff = loud(0.0), own = dsp::gain_to_db(loud(30.0) / stiff), deep = dsp::gain_to_db(loud(100.0) / stiff);
    check(own < -0.2 && own > -2.0, "the circuit's own supply at full drive, dB", own);
    check(deep < own - 0.5, "SAG at 100 %, dB", deep);
}

// What the core adds or takes at `hz`: the RMS of the difference from the same
// amplifier with no core, dB under that amplifier's output.
double core_share_db(double hz) {
    CascadeChannel v = bare();
    v.parts.primary_h = 4.55;
    Amp linear(v);
    v.parts.saturation_hz = 70.0;
    Amp iron(v);
    double diff = 0.0, all = 0.0;
    for (int i = 0; i < 96000; ++i) {
        const double x = 100.0 * std::sin(dsp::kTwoPi * hz * i / kRate);
        const double a = linear.p.output(x), b = iron.p.output(x);
        if (i < 48000) continue;
        diff += (b - a) * (b - a);
        all += a * a;
    }
    return 10.0 * std::log10(diff / all + 1e-30);
}

void transformer() {
    const auto low = [](double henries) {
        CascadeChannel v = bare();
        v.parts.primary_h = henries;
        Amp a(v), b(v);
        return dsp::gain_to_db(a.play(1.0, 40.0, 0.5, 0.1) / b.play(1.0, 1000.0, 0.5, 0.1));
    };
    const double less = low(4.55) - low(40.0);
    check(less < -0.5, "less primary inductance: less 40 Hz, dB", less);
    const double deep = core_share_db(40.0), high = core_share_db(1000.0);
    check(deep > -45.0, "a saturating core is heard on a loud 40 Hz, dB", deep);
    check(high < deep - 40.0, "and not at 1 kHz, dB", high);
}

// A cathode resistor carries the pair's current: a long loud passage moves the
// bias colder, and the quiet one after it starts lower.
void cathode_bias() {
    CascadeChannel v = bare();
    v.power = voicing::small_pentodes();
    v.parts.pairs = 1.0;
    v.parts.cathode_ohms = 120.0;
    v.parts.cathode_f = 220e-6;
    v.parts.cathode_full_a = 0.020;
    Amp a(v);
    a.play(60.0, 1000.0, 0.3, 0.01);
    const double soon = a.play(1.0, 1000.0, 0.006, 0.002);
    const double late = a.play(1.0, 1000.0, 0.5, 0.002);
    const double moved = dsp::gain_to_db(soon / late);
    check(moved < -0.05, "cathode bias: quiet tone after a loud one, dB", moved);
}

}  // namespace

int main() {
    inverter();
    blocking();
    supply_sag();
    transformer();
    cathode_bias();
    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
