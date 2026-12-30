// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cascade engine's printed parts (cascade.h), each alone on a small head:
// what it moves, which way and by how much, against the same head without it.
#include <cmath>
#include <cstdio>
#include <vector>

#include "heads/head_engine.h"
#include "heads/voicing.h"
#include "sonora/dsp/math.h"

namespace {

using namespace sonora;
using namespace sonora::native::amp;

constexpr double kFs = 48000.0;
int failures = 0;

void check(bool ok, const char* what, double value) {
    std::printf("%s %-52s %+8.2f\n", ok ? "ok  " : "FAIL", what, value);
    failures += !ok;
}

// Two clean stages and nothing that colours them more than it must.
CascadeChannel plain() {
    CascadeChannel c;
    voicing::add(c, cascade_stage(2.7e3, 5.0, 30e3, 0.05, 68e3));
    voicing::add(c, cascade_stage(1.5e3, 5.0, 30e3, 0.3, 470e3));
    c.stack = voicing::kDriveStack;
    c.stack_after = 1;
    c.gain_at_noon = 0.1;
    c.drive_at_noon = 0.1;
    c.snub_hz = 20e3;
    c.power = voicing::beam_tetrodes(0.0);
    c.knobs.gain = voicing::knob(HeadKnob::Gain);
    // Without tone knobs the stack is never solved.
    voicing::tone_bank(c.knobs, 0);
    return c;
}

HeadKnobs knobs(double gain, bool bright = false) {
    HeadKnobs k;
    k.pos[at(HeadKnob::Gain)] = gain;
    k.pos[at(HeadKnob::Bright)] = bright ? 1.0 : 0.0;
    return k;
}

std::vector<float> play(const CascadeChannel& c, const HeadKnobs& k, std::vector<float> x) {
    HeadSpec spec;
    spec.cascade = {true, c};
    HeadEngine head;
    if (!head.prepare(spec, HeadQuality::Eco, kFs, 1)) {
        check(false, "prepare", 0.0);
        return x;
    }
    head.set_knobs(k, true);
    head.reset();
    for (std::size_t p = 0; p + HeadEngine::kChunk <= x.size(); p += HeadEngine::kChunk) {
        float* io[2] = {x.data() + p, nullptr};
        head.process(io, HeadEngine::kChunk);
    }
    return x;
}

// The amplitude of `hz` (a whole number of cycles in the window) in [from, from + n).
double tone(const std::vector<float>& y, double hz, std::size_t from, std::size_t n) {
    double re = 0.0, im = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = dsp::kTwoPi * hz * static_cast<double>(i) / kFs;
        re += y[from + i] * std::cos(w);
        im += y[from + i] * std::sin(w);
    }
    return 2.0 * std::hypot(re, im) / static_cast<double>(n);
}

// Treble (`hi`) over bass (`lo`) for a small signal, dB. The head's own level
// calibration cancels in the ratio.
double tilt(const CascadeChannel& c, const HeadKnobs& k, double lo, double hi) {
    const auto at_hz = [&](double hz) {
        std::vector<float> x(48000);
        for (std::size_t n = 0; n < x.size(); ++n)
            x[n] = static_cast<float>(1e-3 * std::sin(dsp::kTwoPi * hz * static_cast<double>(n) / kFs));
        return tone(play(c, k, x), hz, 24000, 24000);
    };
    return dsp::gain_to_db(at_hz(hi) / at_hz(lo));
}

void cathode_shelf() {
    CascadeChannel c = plain();
    const double before = tilt(c, knobs(0.5), 30.0, 3000.0);
    c.cathode_f[0] = 0.68e-6;  // 2.7k: a zero at 87 Hz
    const double moved = tilt(c, knobs(0.5), 30.0, 3000.0) - before;
    check(moved > 3.0 && moved < 12.0, "cathode 2.7k//0.68u: 30 Hz under 3 kHz, dB", moved);
}

void series_shelf() {
    CascadeChannel c = plain();
    const double before = tilt(c, knobs(0.5), 100.0, 6000.0);
    c.shelf_floor[1] = 0.5;
    c.shelf_hz[1] = 720.0;
    const double moved = tilt(c, knobs(0.5), 100.0, 6000.0) - before;
    check(moved > 5.0 && moved < 6.5, "series shelf of floor 0.5: 6 kHz over 100 Hz, dB", moved);
}

void bright_capacitor() {
    CascadeChannel c = plain();
    c.knobs.bright = voicing::knob(HeadKnob::Bright);
    c.bright_max = 0.0;
    const double off = tilt(c, knobs(0.2), 200.0, 8000.0);
    c.bright_cap_f = 500e-12;
    check(std::fabs(tilt(c, knobs(0.2), 200.0, 8000.0) - off) < 0.05, "bright capacitor, switch out: no change, dB", 0.0);
    const double on = tilt(c, knobs(0.2, true), 200.0, 8000.0) - off;
    check(on > 4.0, "bright capacitor in, Gain 2: 8 kHz over 200 Hz, dB", on);
    const double full = tilt(c, knobs(1.0, true), 200.0, 8000.0) - tilt(c, knobs(1.0), 200.0, 8000.0);
    check(std::fabs(full) < 0.2, "bright capacitor in, Gain 10: nothing, dB", full);
}

void jumpered_parts() {
    CascadeChannel c = plain();
    c.jumpered = true;
    c.knobs.gain2 = voicing::knob(HeadKnob::Gain2);
    const double before = tilt(c, knobs(0.2), 200.0, 8000.0);
    c.gain_cap_f = 5e-9;
    const double cap = tilt(c, knobs(0.2), 200.0, 8000.0) - before;
    check(cap > 2.0, "jumpered bright-pot capacitor: 8 kHz over 200 Hz, dB", cap);
    const double with = tilt(c, knobs(0.2), 40.0, 3000.0);
    c.jumper_cathode_f = 0.68e-6;
    c.jumper_r_cathode = 2.7e3;
    const double shelf = tilt(c, knobs(0.2), 40.0, 3000.0) - with;
    check(shelf > 0.5, "jumpered bright cathode: 40 Hz under 3 kHz, dB", shelf);
}

void middle_and_treble() {
    CascadeChannel c = plain();
    c.knobs.middle = kNoKnob;
    const double half = tilt(c, knobs(0.5), 100.0, 600.0);
    c.middle_fixed = 1.0;
    const double full = tilt(c, knobs(0.5), 100.0, 600.0) - half;
    check(full > 0.5, "fixed middle at the whole 25k: more 600 Hz, dB", full);
    const double linear = tilt(c, knobs(0.5), 600.0, 5000.0);
    c.treble_log = true;
    const double logged = tilt(c, knobs(0.5), 600.0, 5000.0) - linear;
    check(logged < -2.0, "log Treble at noon: less 5 kHz, dB", logged);
}

// A loud burst charges the coupling capacitor; a quiet tone right after it is
// held down and comes back as the leak empties it.
void grid_blocking() {
    CascadeChannel c = plain();
    c.gain_at_noon = 3.0;
    c.stage[1].high_pass_hz = 3.0;  // a slow leak: recovery the test can see
    const auto recovery = [&](double farads) {
        c.coupling_f[1] = farads;
        std::vector<float> x(48000);
        for (std::size_t n = 0; n < x.size(); ++n)
            x[n] = static_cast<float>((n < 4800 ? 0.5 : 0.002) * std::sin(dsp::kTwoPi * 1000.0 * n / kFs));
        const auto y = play(c, knobs(0.5), x);
        return dsp::gain_to_db(tone(y, 1000.0, 5040, 960) / tone(y, 1000.0, 46080, 960));
    };
    const double without = recovery(0.0), with = recovery(22e-9);
    check(with < without - 1.0, "blocking: quiet tone 5 ms after a burst, dB moved", with - without);
}

}  // namespace

int main() {
    cathode_shelf();
    series_shelf();
    bright_capacitor();
    jumpered_parts();
    middle_and_treble();
    grid_blocking();
    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
