// SPDX-License-Identifier: GPL-3.0-or-later
//
// The end of a corrected note (ADR-0360 section 7, "tuner release").
//
// While the input is aligned the shifter reads each grain up to one period
// behind its synthesis mark. When the alignment ends, reading the next grain
// at the mark is a phase jump of that much, cross-faded over half a period:
// the two grains cancel where they meet. On a steady tone that is a dip in
// the envelope, deepest when the jump is half a period; it was heard as a
// click at breathy tails and at every voicing dropout inside a note.
//
// - The shifter alone: a sine, aligned and shifted, then not aligned, at
//   eight points of the lag's sweep and both signs of the shift. The
//   envelope (RMS over half a period, which is flat on a sine) and the
//   second difference against the steady state's own.
// - The processor: a corrected sine that drops under the detector's gate
//   and goes on sounding, so the release happens on a signal whose envelope
//   is known.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/tuner.h"
#include "sonora/native/tuner_pitch.h"
#include "suite_parts.h"
#include "suite_signals.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Suite;
using tuner_test::fmt;

struct Seam {
    double envelope_db = 0.0;  // worst departure of the envelope from the tone's
    double d2_ratio = 0.0;     // peak second difference over the steady state's
};

double peak_d2(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double top = 0.0;
    for (std::size_t i = from + 1; i + 1 < to; ++i)
        top = std::max(top, std::fabs(static_cast<double>(y[i + 1]) - 2.0 * y[i] + y[i - 1]));
    return top;
}

// A 200 Hz sine through the shifter alone: aligned at `ratio` until sample
// `change`, not aligned after it.
Seam shifter_seam(double fs, double ratio, std::size_t change) {
    const double period = fs / 200.0, amp = 0.25;
    tuner::PsolaShifter sh;
    sh.prepare(fs, 100.0, 1);
    // The landing takes at most 250 periods; all of it is looked at.
    const std::size_t n = change + sh.latency() + static_cast<std::size_t>(300.0 * period);
    std::vector<float> x(n), y(n);
    for (std::size_t i = 0; i < n; ++i) x[i] = static_cast<float>(amp * std::sin(dsp::kTwoPi * static_cast<double>(i) / period));
    for (std::size_t i = 0; i < n; ++i) sh.tick(&x[i], &y[i], period, ratio, i < change);
    Seam r;
    const auto half = static_cast<std::size_t>(std::lround(0.5 * period));
    r.envelope_db = tuner_test::worst_envelope_db(y, change, n, half, amp / std::sqrt(2.0));
    const double steady = peak_d2(y, change - static_cast<std::size_t>(20.0 * period), change);
    r.d2_ratio = peak_d2(y, change, n) / std::max(steady, 1e-12);
    return r;
}

void shifter_release(Suite& s) {
    const double fs = 48000.0, period = fs / 200.0;
    Seam worst;
    double worst_at = 0.0;
    for (double ct : {50.0, -50.0}) {
        const double ratio = std::pow(2.0, ct / 1200.0);
        // The lag behind the mark is a sawtooth that takes period / |ratio - 1|
        // samples to sweep one period: eight changes an eighth of it apart
        // meet eight different lags, whatever its phase.
        const double sweep = period / std::fabs(ratio - 1.0);
        for (int k = 0; k < 8; ++k) {
            const auto change = static_cast<std::size_t>(0.5 * fs + k * sweep / 8.0);
            const Seam r = shifter_seam(fs, ratio, change);
            if (r.envelope_db > worst.envelope_db) {
                worst.envelope_db = r.envelope_db;
                worst_at = ct < 0.0 ? -(k + 1.0) : k + 1.0;
            }
            worst.d2_ratio = std::max(worst.d2_ratio, r.d2_ratio);
        }
    }
    s.check_le("release, shifter alone, 200 Hz sine at +-50 cents, aligned then not, 8 lags: worst envelope departure",
               worst.envelope_db, s.bar("release.envelope_db"), "dB",
               fmt("RMS over half a period; worst at lag %.0f of 8 (sign: of the shift)", std::fabs(worst_at), 0.0, 0.0));
    s.check_le("release, same: peak second difference at the change over the steady state's", worst.d2_ratio,
               s.bar("release.d2_ratio"), "x");
}

// A sine 30 cents flat, corrected hard, that falls to -76 dBFS over 10 ms at
// `drop` and goes on: under the detector's -70 dBFS gate it is no voice, so
// the hold runs out and the correction is released on a tone still there.
double processor_seam(Suite& s, double fs, double f_in, std::size_t drop) {
    const double hi = std::pow(10.0, -12.0 / 20.0), lo = std::pow(10.0, -76.0 / 20.0);
    const auto fade = static_cast<std::size_t>(0.01 * fs);
    const std::size_t n = drop + fade + static_cast<std::size_t>(0.9 * fs);
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) {
        double g = hi;
        if (i >= drop + fade) g = lo;
        else if (i >= drop) g = lo + (hi - lo) * (0.5 + 0.5 * std::cos(dsp::kPi * static_cast<double>(i - drop) / static_cast<double>(fade)));
        x[i] = static_cast<float>(g * std::sin(dsp::kTwoPi * f_in * static_cast<double>(i) / fs));
    }
    auto p = s.make();
    measure::apply(*p, {{"range", 1.0f}, {"speed", 0.0f}, {"amount", 100.0f}, {"scale", 0.0f}, {"key", 0.0f}});
    p->prepare(fs, 128, 1);
    const std::vector<float> y = measure::render(*p, Chans(1, x))[0];
    // From 40 ms after the fade (the detector's window and the grains that
    // straddle it are past) for 0.6 s: the hold, the release and the landing.
    const std::size_t from = drop + fade + p->latency() + static_cast<std::size_t>(0.04 * fs);
    const std::size_t to = std::min(y.size(), from + static_cast<std::size_t>(0.6 * fs));
    if (to <= from) return 1e9;
    const auto half = static_cast<std::size_t>(std::lround(0.5 * fs / f_in));
    return tuner_test::worst_envelope_db(y, from, to, half, lo / std::sqrt(2.0));
}

void processor_release(Suite& s) {
    const double fs = 48000.0;
    const double f_in = 220.0 * std::pow(2.0, -30.0 / 1200.0);
    const double sweep = (fs / f_in) / (std::pow(2.0, 30.0 / 1200.0) - 1.0);
    double worst = 0.0;
    for (int k = 0; k < 4; ++k)
        worst = std::max(worst, processor_seam(s, fs, f_in, static_cast<std::size_t>(0.7 * fs + k * sweep / 4.0)));
    s.check_le("release, processor, hard retune of a sine 30 cents flat that drops under the gate, 4 lags: worst envelope departure",
               worst, s.bar("release.envelope_db"), "dB", "RMS over half a period, against the tone's own level");
}

// A sine 25 cents sharp of A3 that steps to C4 (25 cents sharp) and back,
// corrected hard at speed 0. A sine's second difference is its amplitude
// times (2 pi f / fs)^2, so a grain read off its peak shows up against the
// input's own, 5 ms window by 5 ms window (the input's largest over the
// window and its neighbours, so the step itself is allowed for). The held
// period lags a step by a few frames; grains read at the edge of the peak
// search instead of on the peak clicked at 2.2 x here.
void processor_step(Suite& s) {
    const double fs = 48000.0, amp = 0.25;
    auto f0 = [](double t) { return 440.0 * std::pow(2.0, ((t >= 1.0 && t < 2.0 ? 60.25 : 57.25) - 69.0) / 12.0); };
    const auto n = static_cast<std::size_t>(3.0 * fs);
    std::vector<float> x(n);
    double phase = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        phase += dsp::kTwoPi * f0(static_cast<double>(i) / fs) / fs;
        x[i] = static_cast<float>(amp * std::sin(phase) * std::min(1.0, static_cast<double>(i) / (0.01 * fs)));
    }
    auto p = s.make();
    measure::apply(*p, {{"range", 1.0f}, {"speed", 0.0f}, {"amount", 100.0f}, {"scale", 0.0f}, {"key", 0.0f}});
    p->prepare(fs, 128, 1);
    const std::vector<float> y = measure::render(*p, Chans(1, x))[0];
    const std::size_t lat = p->latency(), w = static_cast<std::size_t>(0.005 * fs);
    std::vector<double> din, dout;
    for (std::size_t from = static_cast<std::size_t>(0.5 * fs); from + w + lat + 1 < n; from += w) {
        din.push_back(peak_d2(x, from - 1, from + w + 1));
        dout.push_back(peak_d2(y, from + lat - 1, from + lat + w + 1));
    }
    double worst = 0.0, worst_at = 0.0;
    for (std::size_t k = 1; k + 1 < din.size(); ++k) {
        const double ratio = dout[k] / std::max({din[k - 1], din[k], din[k + 1], 1e-12});
        if (ratio > worst) {
            worst = ratio;
            worst_at = 0.5 + static_cast<double>(k * w) / fs;
        }
    }
    s.check_le("release, processor, hard retune at speed 0, a sine stepping A3 to C4 and back: peak second difference over the input's",
               worst, s.bar("release.d2_ratio"), "x", fmt("worst at %.3f s; 5 ms windows", worst_at, 0.0, 0.0));
}

}  // namespace

void tuner_release(Suite& s) {
    shifter_release(s);
    processor_release(s);
    processor_step(s);
}

}  // namespace sonora::native::suites
