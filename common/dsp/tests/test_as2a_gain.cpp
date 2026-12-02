// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A audio path's gain: neutral at minimum reduction, the divider the
// cell's shunt makes, the Limit switch, the GAIN make-up, the level the tap
// reports (ADR-0356, "Measurement bars"). The reference numbers are the
// owner's ngspice netlist (dist/simulacao/asa.py) with T2 at 3200:600 and the
// cell in parallel with the 100k at the grid, run at 1 kHz: 37.86 dB from the
// primary to the secondary with the cell dark and Limit closed, then -2.95,
// -5.68 and -14.07 dB for a cell of 100k, 43.9k and 10k; Limit open is 0.5 dB
// lower. The model agreed to 0.06 dB when it was prototyped.
#include <cmath>
#include <cstdio>
#include <vector>

#include "as2a_util.h"
#include "check.h"

namespace {

using namespace as2a_test;
using sonora::dsp::As2aAudioPath;

constexpr double kRates[] = {44100.0, 48000.0, 96000.0};
constexpr int kPeriod = 48;  // samples; the tone is fs / 48, about 1 kHz
constexpr double kCps = 1.0 / kPeriod;

int test_neutral_at_minimum_reduction() {
    for (double fs : kRates) {
        for (unsigned f : {1u, 4u}) {
            As2aAudioPath p;
            CHECK(p.prepare(fs, f, 512));
            const double g = tone_gain_db(p, kCps, -40.0, 20 * kPeriod, 40 * kPeriod);
            std::printf("neutral: %.0f Hz, %ux: %+.3f dB\n", fs, f, g);
            CHECK(std::fabs(g) < 0.3);
        }
    }
    return 0;
}

int test_circuit_gain_matches_spice() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 1, 512));
    const double g = db(p.circuit_gain());
    std::printf("circuit gain at minimum reduction: %.2f dB (ngspice 37.86)\n", g);
    CHECK(std::fabs(g - 37.86) < 0.6);
    return 0;
}

int test_limit_switch() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 1, 512));
    p.set_limit_closed(false);
    // reset() snaps the smoothed switch to its target.
    const double open = tone_gain_db(p, kCps, -40.0, 20 * kPeriod, 40 * kPeriod);
    std::printf("limit open: %+.3f dB (expected -0.5)\n", open);
    CHECK(std::fabs(open + 0.5) < 0.2);
    p.set_limit_closed(true);
    const double closed = tone_gain_db(p, kCps, -40.0, 20 * kPeriod, 40 * kPeriod);
    CHECK(std::fabs(closed) < 0.3);
    return 0;
}

// Divider of the front end against the dark cell, in dB: Rb / (Rs + Rb).
double divider_db(double cell, double rs) {
    const auto frac = [rs](double c) {
        const double rb = 1.0 / (1.0 / 100e3 + 1.0 / c);
        return rb / (rs + rb);
    };
    return db(frac(cell) / frac(1e9));
}

int test_gain_against_shunt() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 1, 512));
    const double spice[] = {-2.95, -5.68, -14.07};
    const double cells[] = {100e3, 43.9e3, 10e3};
    for (int i = 0; i < 3; ++i) {
        const double g = tone_gain_db(p, kCps, -50.0, 20 * kPeriod, 40 * kPeriod, cells[i]);
        std::printf("cell %.1f k: %+.2f dB (ngspice %.2f, divider %.2f)\n", cells[i] / 1e3, g, spice[i],
                    divider_db(cells[i], 68e3));
        CHECK(std::fabs(g - spice[i]) < 0.4);
        CHECK(std::fabs(g - divider_db(cells[i], 68e3)) < 0.4);
    }
    return 0;
}

int test_tap_is_node_a_at_plan_scale() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 1, 512));
    // Dark cell, Limit closed: A = vs (R10 + Rb) / (Rs + Rb) with R10 = 0,
    // vs = 0.5 of the primary, the primary 4.361 V peak at 0 dBFS.
    const double amp_db = -20.0;
    for (double cell : {0.0, 10e3}) {
        const double rb = cell > 0.0 ? 1.0 / (1.0 / 100e3 + 1.0 / cell) : 100e3;
        const double expect = from_db(amp_db) * 4.361045552 * 0.5 * rb / (68e3 + rb);
        const Run r = run_tone(p, kCps, amp_db, 60 * kPeriod, cell);
        const double a = component(r.tap, 20 * kPeriod, 40 * kPeriod, kCps);
        std::printf("tap, cell %.0f: %.5f V (expected %.5f)\n", cell, a, expect);
        CHECK(std::fabs(a / expect - 1.0) < 0.02);
    }
    return 0;
}

int test_gain_knob() {
    As2aAudioPath p;
    CHECK(p.prepare(48000.0, 4, 512));
    const double base = tone_gain_db(p, kCps, -50.0, 20 * kPeriod, 20 * kPeriod);
    for (float setting : {12.0f, -12.0f, 40.0f, -40.0f}) {
        p.set_output_gain_db(setting);
        // reset() snaps the smoothed gain to its target.
        const double g = tone_gain_db(p, kCps, -50.0, 20 * kPeriod, 20 * kPeriod) - base;
        const double want = setting > 24.0f ? 24.0 : (setting < -12.0f ? -12.0 : setting);
        std::printf("GAIN %+.0f: %+.3f dB (expected %+.0f)\n", setting, g, want);
        CHECK(std::fabs(g - want) < 0.05);
    }
    return 0;
}

// A key equal to the input gives the tap process() reports, bit for bit, at
// every factor, with a moving cell and the Limit switch open: the external
// key with nothing routed is the switch off (plugins/native/format nokey).
int test_key_path_is_the_tap() {
    for (unsigned f : {1u, 4u, 8u}) {
        As2aAudioPath p;
        CHECK(p.prepare(48000.0, f, 16));
        p.set_limit_closed(false);
        const std::size_t n = 4000;
        std::vector<float> x(n), y(n), tap(n), key(n), shunt(n);
        for (std::size_t i = 0; i < n; ++i) {
            x[i] = static_cast<float>(0.25 * std::sin(2.0 * kPi * static_cast<double>(i) / 97.0));
            shunt[i] = static_cast<float>(1.0e6 / (1.0 + static_cast<double>(i) / 40.0));
        }
        p.reset();
        for (std::size_t s = 0; s < n; s += 16) {
            p.process(x.data() + s, y.data() + s, 16, shunt.data() + s, tap.data() + s);
            p.process_key(x.data() + s, 16, shunt.data() + s, key.data() + s);
        }
        std::size_t differ = 0;
        for (std::size_t i = 0; i < n; ++i) differ += tap[i] != key[i];
        std::printf("key path %ux: %zu of %zu samples differ from the tap\n", f, differ, n);
        CHECK(differ == 0);
    }
    return 0;
}

int test_eco_and_standard_agree() {
    As2aAudioPath eco, std4;
    CHECK(eco.prepare(48000.0, 1, 512));
    CHECK(std4.prepare(48000.0, 4, 512));
    for (double cell : {0.0, 20e3}) {
        const double a = tone_gain_db(eco, kCps, -40.0, 20 * kPeriod, 40 * kPeriod, cell);
        const double b = tone_gain_db(std4, kCps, -40.0, 20 * kPeriod, 40 * kPeriod, cell);
        std::printf("eco %.3f, 4x %.3f (cell %.0f)\n", a, b, cell);
        CHECK(std::fabs(a - b) < 0.1);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_neutral_at_minimum_reduction();
    failed += test_circuit_gain_matches_spice();
    failed += test_limit_switch();
    failed += test_gain_against_shunt();
    failed += test_tap_is_node_a_at_plan_scale();
    failed += test_gain_knob();
    failed += test_eco_and_standard_agree();
    failed += test_key_path_is_the_tap();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("dsp as2a gain: all passed\n");
    return 0;
}
