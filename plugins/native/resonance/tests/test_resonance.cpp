// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Resonance, what it finds and what it leaves alone (ADR-0397 section 6).
// The bounds were set from a numerical model of the same algorithm, with
// room: the comment at each gives the model's figure.
#include <algorithm>
#include <cmath>

#include "fixture.h"

namespace rs_test {

using namespace sonora::native::resonance;

namespace {

constexpr auto kSecond = static_cast<std::size_t>(kFs);
// Everything to the threshold, no cap in the way.
const Settings kFull = {{kDepth, 100.0f}, {kMaxCut, 24.0f}};

double change_db(const Stereo& in, const Stereo& out, double lo, double hi, std::size_t from = kSecond) {
    return level_db(out.l, lo, hi, from) - level_db(in.l, lo, hi, from);
}

// Depth 0 is the input, late by the reported latency, at every rate.
void identity() {
    for (double fs : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const Stereo x = stereo(white(kSecond / 2, 1), white(kSecond / 2, 2));
        for (float mode : {0.0f, 1.0f}) {
            auto p = make({{kDepth, 0.0f}, {kMode, mode}}, fs);
            const std::uint32_t want = fs < 50000.0 ? 2560u : fs < 100000.0 ? 5120u : 10240u;
            CHECK(p->latency() == want, "%u at %.0f", p->latency(), fs);
            const Stereo y = render(*p, x);
            const double worst = std::max(worst_difference(x.l, y.l), worst_difference(x.r, y.r));
            CHECK(worst <= 1e-6, "%.3g at %.0f, mode %.0f", worst, fs, static_cast<double>(mode));
        }
    }
}

// A tone in noise, anywhere in the range, comes down; an octave off nothing
// moves. Model: -9.5 dB at 14 kHz to -18.8 dB at 1.5 kHz, neighbours 0.03 dB.
void finds_a_resonance_anywhere() {
    for (double hz : {1500.0, 3000.0, 6000.0, 9200.0, 14000.0}) {
        const Stereo x = both(mix(white(3 * kSecond, 3), 0.05, tone(3 * kSecond, hz, 0.05), 1.0));
        const Stereo y = run(kFull, x);
        const double peak = change_db(x, y, hz - 30.0, hz + 30.0);
        const double above = change_db(x, y, hz * 1.6, std::min(hz * 2.2, 23000.0)), below = change_db(x, y, hz / 2.2, hz / 1.6);
        CHECK(peak < -8.0, "%.0f Hz: %.2f dB", hz, peak);
        CHECK(std::fabs(above) < 0.15 && std::fabs(below) < 0.15, "%.0f Hz: %.3f above, %.3f below", hz, above, below);
        // As it is inserted, untouched controls. Model: -6.6 to -9.0 dB.
        const double as_inserted = change_db(x, run({}, x), hz - 30.0, hz + 30.0);
        CHECK(as_inserted < -5.0 && as_inserted > -9.2, "%.0f Hz, defaults: %.2f dB", hz, as_inserted);
    }
}

// Four cymbal strokes: a wash of noise that dies in 0.25 s with a partial at
// 9.2 kHz that rings on. The partial's stand over its half octave falls from
// 7.7 dB to about 0; the wash under it keeps its level (model 0.02 dB).
void calms_a_ringing_cymbal() {
    const std::size_t n = 4 * kSecond;
    const Signal raw = white(n, 5);
    Signal x(n);
    double low = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        low += 0.4 * (raw[i] - low);  // one-pole: the wash has little body
        const double t = static_cast<double>(i) / kFs;
        for (int k = 0; k < 4 && t >= k; ++k) {
            x[i] += 0.1 * (raw[i] - low) * std::exp(-(t - k) / 0.25);
            x[i] += 0.05 * std::sin(2.0 * kPi * 9200.0 * t) * std::exp(-(t - k) / 0.6);
        }
    }
    const Stereo in = both(x), out = run({}, in);
    const auto stands_over = [](const std::vector<float>& s) {
        const double around = std::pow(10.0, level_db(s, 6505.0, 8684.0) / 10.0) + std::pow(10.0, level_db(s, 9747.0, 13011.0) / 10.0);
        return level_db(s, 8938.0, 9470.0) - 10.0 * std::log10(around);
    };
    const double before = stands_over(in.l), after = stands_over(out.l);
    CHECK(before > 4.0 && after < before - 5.0, "%.2f dB before, %.2f after", before, after);
    const double wash = change_db(in, out, 4200.0, 7000.0, 0);
    CHECK(std::fabs(wash) < 0.2, "%.3f dB", wash);
}

// Noise has no resonance: no third octave of it moves. Model: 0.03 dB.
void leaves_noise_alone() {
    const Stereo x = both(mix(white(3 * kSecond, 7), 0.1, white(3 * kSecond, 7), 0.0));
    const Stereo y = run({}, x);
    for (double hz = 1000.0; hz < 15000.0; hz *= 1.2599) {
        const double d = change_db(x, y, hz * 0.89, hz * 1.12);
        CHECK(std::fabs(d) < 0.15, "%.0f Hz: %.3f dB", hz, d);
    }
}

// A hit raises every band together and is no resonance. Model: 0.04 dB at
// full depth.
void leaves_hits_alone() {
    Signal x = white(3 * kSecond, 9);
    for (std::size_t i = 0; i < x.size(); ++i) x[i] *= 0.3 * std::exp(-static_cast<double>(i % (kSecond / 2)) / (0.08 * kFs));
    const Stereo in = both(x), out = run({{kDepth, 100.0f}}, in);
    const double d = change_db(in, out, 1000.0, 16000.0);
    CHECK(std::fabs(d) < 0.2, "%.3f dB", d);
    const auto top = [](const std::vector<float>& s) {
        float m = 0.0f;
        for (float v : s) m = std::max(m, std::fabs(v));
        return 20.0 * std::log10(m);
    };
    CHECK(std::fabs(top(out.l) - top(in.l)) < 0.5, "%.3f dB", top(out.l) - top(in.l));
}

// A sung note's harmonics are its sound, not resonances. Model: 0.07 dB.
void leaves_harmonics_alone() {
    Signal x = mix(white(3 * kSecond, 11), 0.002, white(3 * kSecond, 11), 0.0);
    for (int k = 1; k < 80; ++k) {
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] += 0.1 / k * std::sin(2.0 * kPi * 220.0 * k * static_cast<double>(i) / kFs + k * k);
    }
    const Stereo in = both(x), out = run({}, in);
    CHECK(std::fabs(change_db(in, out, 1000.0, 3000.0)) < 0.3, "%.3f dB", change_db(in, out, 1000.0, 3000.0));
    CHECK(std::fabs(change_db(in, out, 3000.0, 8000.0)) < 0.3, "%.3f dB", change_db(in, out, 3000.0, 8000.0));
}

// 42 dB quieter, the same cuts: the output is the same signal, 42 dB down.
// (A power of two, so the input itself is scaled exactly.)
void works_at_any_level() {
    const Signal x = mix(white(2 * kSecond, 13), 0.1, tone(2 * kSecond, 3000.0, 0.1), 1.0);
    const Stereo loud = run({}, both(x)), quiet = run({}, both(mix(x, 1.0 / 128.0, x, 0.0)));
    double worst = 0.0;
    for (std::size_t i = 0; i < loud.l.size(); ++i) worst = std::max(worst, std::fabs(loud.l[i] - 128.0 * quiet.l[i]));
    CHECK(worst < 1e-5, "%.3g", worst);
}

// The tone sounds from 1 s to 2 s only. While it does it is cut, and before
// it starts and half a second after it ends nothing is (the default release
// is 120 ms). Model: a 20 dB cut within 0.1 s, 0.65 dB left at 0.5 s.
void acts_only_while_it_lasts() {
    const Signal noise = white(4 * kSecond, 15), t = tone(4 * kSecond, 3000.0, 0.08);
    Signal x(noise.size());
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = 0.05 * noise[i] + (i >= kSecond && i < 2 * kSecond ? t[i] : 0.0);
    const Stereo in = both(x), out = run(kFull, in);
    const auto over = [&](double from, double seconds) {
        const auto a = static_cast<std::size_t>(from * kFs), n = static_cast<std::size_t>(seconds * kFs);
        return level_db(out.l, 2900.0, 3100.0, a, n) - level_db(in.l, 2900.0, 3100.0, a, n);
    };
    CHECK(std::fabs(over(0.1, 0.7)) < 0.5, "before: %.2f dB", over(0.1, 0.7));
    CHECK(over(1.2, 0.7) < -10.0, "during: %.2f dB", over(1.2, 0.7));
    CHECK(std::fabs(over(2.6, 1.3)) < 0.5, "after: %.2f dB", over(2.6, 1.3));
}

void keeps_inside_its_limits() {
    // A resonance under Low is not its business.
    const Stereo below = both(mix(white(3 * kSecond, 17), 0.05, tone(3 * kSecond, 700.0, 0.05), 1.0));
    CHECK(std::fabs(change_db(below, run(kFull, below), 670.0, 730.0)) < 0.05);
    Settings wide = kFull;
    wide.push_back({kLow, 20.0f});
    CHECK(change_db(below, run(wide, below), 670.0, 730.0) < -10.0);
    // Nor one over High.
    const Stereo above = both(mix(white(3 * kSecond, 19), 0.05, tone(3 * kSecond, 9200.0, 0.05), 1.0));
    Settings narrow = kFull;
    narrow.push_back({kHigh, 5000.0f});
    CHECK(std::fabs(change_db(above, run(narrow, above), 9170.0, 9230.0)) < 0.05);
    // Max cut is a promise. Model: -3.00 dB.
    const double capped = change_db(above, run({{kDepth, 100.0f}, {kMaxCut, 3.0f}}, above), 9170.0, 9230.0);
    CHECK(capped > -3.1 && capped < -2.8, "%.3f dB", capped);
}

// What is left and what is taken are the input, sample for sample.
void delta_is_what_was_taken() {
    const Stereo x = both(mix(white(2 * kSecond, 21), 0.05, tone(2 * kSecond, 6000.0, 0.05), 1.0));
    for (float amount : {100.0f, 60.0f}) {
        const Stereo left = run({{kMix, amount}}, x), taken = run({{kMix, amount}, {kListen, 1.0f}}, x);
        std::vector<float> sum(x.l.size());
        for (std::size_t i = 0; i < sum.size(); ++i) sum[i] = left.l[i] + taken.l[i];
        CHECK(worst_difference(sum, x.l) < 1e-6, "%.3g", worst_difference(sum, x.l));
        CHECK(level_db(taken.l, 5970.0, 6030.0, kSecond / 2) - level_db(taken.l, 1500.0, 4000.0, kSecond / 2) > 20.0);
    }
}

// The work is spread over the callbacks; the sound must not know how.
void same_for_any_block_and_no_heap() {
    const Stereo x = stereo(mix(white(kSecond, 23), 0.1, tone(kSecond, 5000.0, 0.1), 1.0), white(kSecond, 24));
    auto reference = make({{kMode, 1.0f}});
    long allocations = 0;
    const Stereo want = render(*reference, x, 128, &allocations);
    CHECK(allocations == 0, "%ld heap calls", allocations);
    for (std::uint32_t block : {1u, 37u, 512u, 1700u}) {  // the last over max_frames: the base cuts it
        auto p = make({{kMode, 1.0f}});
        const Stereo y = render(*p, x, block);
        CHECK(worst_difference(want.l, y.l) == 0.0 && worst_difference(want.r, y.r) == 0.0, "block %u", block);
    }
}

void silence_is_silence() {
    auto p = make({{kLow, 20.0f}});
    render(*p, both(white(kSecond, 25)));
    render(*p, both(Signal(kSecond, 0.0)));  // the tail of the noise leaves
    const Stereo y = render(*p, both(Signal(kSecond, 0.0)));
    CHECK(std::all_of(y.l.begin(), y.l.end(), [](float v) { return v == 0.0f; }));
}

}  // namespace

void processor_tests() {
    identity();
    finds_a_resonance_anywhere();
    calms_a_ringing_cymbal();
    leaves_noise_alone();
    leaves_hits_alone();
    leaves_harmonics_alone();
    works_at_any_level();
    acts_only_while_it_lasts();
    keeps_inside_its_limits();
    delta_is_what_was_taken();
    same_for_any_block_and_no_heap();
    silence_is_silence();
}

}  // namespace rs_test
