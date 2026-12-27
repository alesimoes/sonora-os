// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amplifier tone stack (tone_stack.h, ADR-0392): the closed form against
// figures computed apart from this code, the audio path against the closed
// form at every corner of the controls, silence, and a control turned while
// a tone plays.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "check.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/tone_stack.h"

namespace {

using namespace sonora::dsp;

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

const ToneStackCircuit kPaper = {};
const ToneStackCircuit kScooped = {250e3, 250e3, 10e3, 100e3, 120e-12, 100e-9, 47e-9};

// Gain in dB of a sine at f through the stack, by correlation once settled.
double measured_db(const ToneStackCircuit& c, double fs, double t, double l, double m, double f) {
    ToneStack s;
    s.prepare(fs, c);
    s.set(t, l, m);
    // Whole periods, so the correlation has no leakage.
    const int periods = std::max(4, static_cast<int>(f * 0.1));
    const int settle = static_cast<int>(0.4 * fs);
    const int n = static_cast<int>(std::lround(periods * fs / f));
    const double w = kTwoPi * periods / n;
    double re = 0.0, im = 0.0;
    for (int i = -settle; i < n; ++i) {
        const double y = s.tick(std::sin(w * i));
        if (i < 0) continue;
        re += y * std::sin(w * i);
        im += y * std::cos(w * i);
    }
    return db(2.0 / n * std::sqrt(re * re + im * im));
}

// From a nodal solution of the circuit in a separate script: treble at half,
// bass at 0.1 of its resistance.
int test_closed_form() {
    struct Row {
        const ToneStackCircuit* c;
        double mid, f, want;
    };
    const Row rows[] = {
        {&kPaper, 0.5, 100.0, -5.0},   {&kPaper, 0.5, 400.0, -9.7},   {&kPaper, 0.5, 1000.0, -11.4},
        {&kPaper, 0.5, 3000.0, -6.6},  {&kPaper, 0.5, 8000.0, -4.7},  {&kPaper, 0.0, 1000.0, -19.7},
        {&kPaper, 1.0, 1000.0, -8.3},  {&kScooped, 0.5, 100.0, -14.6}, {&kScooped, 0.5, 400.0, -21.3},
        {&kScooped, 0.5, 8000.0, -7.0},
    };
    for (const Row& r : rows) {
        const double got = db(std::abs(tone_stack_response(*r.c, 0.5, 0.1, r.mid, r.f)));
        CHECK_LE(std::fabs(got - r.want), 0.06, "closed form against the nodal solution, dB");
    }
    return 0;
}

int test_audio_path() {
    const double fs = 192000.0;
    const double ends[] = {0.0, 0.5, 1.0};
    for (const ToneStackCircuit* c : {&kPaper, &kScooped})
        for (double t : ends)
            for (double l : ends)
                for (double m : ends)
                    for (double f : {100.0, 1000.0, 8000.0}) {
                        const double want = db(std::abs(tone_stack_response(*c, t, l, m, f)));
                        // Everything down: nothing to compare but the depth.
                        if (want < -60.0) continue;
                        CHECK_LE(std::fabs(measured_db(*c, fs, t, l, m, f) - want), 0.5,
                                 "audio path against the closed form, dB");
                    }
    return 0;
}

int test_silence_and_reset() {
    ToneStack s;
    s.prepare(192000.0, kPaper);
    s.set(0.5, 0.1, 0.5);
    for (int i = 0; i < 1000; ++i) CHECK(s.tick(0.0) == 0.0);
    s.tick(10.0);
    CHECK(s.tick(0.0) != 0.0);
    s.reset();
    CHECK(s.tick(0.0) == 0.0);
    return 0;
}

// Bass swept end to end in 50 ms at control rate under a 100 Hz tone: no
// step larger than the tone itself makes, give or take the control's motion.
int test_moving_control() {
    const double fs = 192000.0;
    ToneStack s;
    s.prepare(fs, kPaper);
    s.set(0.5, 0.0, 0.5);
    double last = 0.0, worst = 0.0, peak = 0.0;
    const int n = static_cast<int>(0.3 * fs), from = static_cast<int>(0.15 * fs), ramp = static_cast<int>(0.05 * fs);
    for (int i = 0; i < n; ++i) {
        if (i % 64 == 0 && i >= from) s.set(0.5, std::min(1.0, static_cast<double>(i - from) / ramp), 0.5);
        const double y = s.tick(std::sin(kTwoPi * 100.0 * i / fs));
        if (i >= from) {
            worst = std::max(worst, std::fabs(y - last));
            peak = std::max(peak, std::fabs(y));
        }
        last = y;
    }
    CHECK(peak > 0.5 && peak < 1.2);
    // A 100 Hz sine at the peak level steps by 2 pi 100 / fs = 0.0033 of it.
    CHECK_LE(worst / peak, 0.02, "largest step while Bass moves / peak");
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_closed_form();
    failed += test_audio_path();
    failed += test_silence_and_reset();
    failed += test_moving_control();
    if (failed == 0) std::puts("tone stack: ok");
    return failed;
}
