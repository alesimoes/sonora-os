// SPDX-License-Identifier: GPL-3.0-or-later
//
// dsp_pluck_synth (ADR-0381, plan §7): the string is bit-identical twice,
// its fundamental is within 1 cent of the asked pitch and its decay within 5 %
// of the asked T60 at 44.1, 48 and 96 kHz, and a palm-muted decay is at least
// three times shorter. Sample-count driven; no wall clock.
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>

#include "sonora/pluck/pluck_string.h"
#include "sonora/pluck/pluck_tuning.h"

using namespace sonora::pluck;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

constexpr double kPi = 3.14159265358979323846;
constexpr double kRates[] = {44100.0, 48000.0, 96000.0};

std::vector<double> render(const StringSpec& s, double rate, double seconds, std::uint64_t seed = 7) {
    PluckString p;
    std::vector<double> out;
    if (!p.start(s, rate, seed)) return out;
    out.resize(static_cast<std::size_t>(seconds * rate));
    for (double& v : out) v = p.tick();
    return out;
}

// |DFT| at `hz` of x[first, first + n) under a Hann window.
double magnitude(const std::vector<double>& x, std::size_t first, std::size_t n, double hz, double rate) {
    double re = 0.0, im = 0.0;
    const double w = 2.0 * kPi * hz / rate;
    for (std::size_t i = 0; i < n; ++i) {
        const double win = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(n - 1));
        re += win * x[first + i] * std::cos(w * double(i));
        im -= win * x[first + i] * std::sin(w * double(i));
    }
    return std::hypot(re, im);
}

// The spectral peak near `hz`, coarse to fine in cents.
double peak_hz(const std::vector<double>& x, double hz, double rate) {
    const std::size_t first = static_cast<std::size_t>(0.2 * rate);
    const std::size_t n = static_cast<std::size_t>(1.0 * rate);
    double best_c = 0.0;
    for (double step : {2.0, 0.25, 0.02}) {
        double centre = best_c, best = -1.0;
        for (int k = -12; k <= 12; ++k) {
            const double c = centre + k * step;
            const double m = magnitude(x, first, n, hz * std::exp2(c / 1200.0), rate);
            if (m > best) best = m, best_c = c;
        }
    }
    return hz * std::exp2(best_c / 1200.0);
}

// T60 of the partial at `hz`: a straight line through its level in dB, from
// 0.15 s until it is 40 dB down or the signal ends.
double t60_at(const std::vector<double>& x, double hz, double rate) {
    const std::size_t n = static_cast<std::size_t>(0.1 * rate);
    const std::size_t hop = n / 2;
    std::vector<double> t, db;
    for (std::size_t first = static_cast<std::size_t>(0.15 * rate); first + n <= x.size(); first += hop) {
        const double level = 20.0 * std::log10(magnitude(x, first, n, hz, rate) + 1e-30);
        if (!db.empty() && level < db.front() - 40.0) break;
        t.push_back((double(first) + 0.5 * double(n)) / rate);
        db.push_back(level);
    }
    if (t.size() < 4) return 0.0;
    double mt = 0, md = 0;
    for (std::size_t i = 0; i < t.size(); ++i) mt += t[i], md += db[i];
    mt /= double(t.size());
    md /= double(t.size());
    double num = 0, den = 0;
    for (std::size_t i = 0; i < t.size(); ++i) num += (t[i] - mt) * (db[i] - md), den += (t[i] - mt) * (t[i] - mt);
    const double slope = num / den;   // dB per second, negative
    return slope < 0.0 ? -60.0 / slope : 0.0;
}

double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

void bit_identical_twice() {
    StringSpec s;
    s.hz = 146.83;
    const auto a = render(s, 48000.0, 1.0, 42);
    const auto b = render(s, 48000.0, 1.0, 42);
    CHECK(!a.empty() && a == b);
    const auto c = render(s, 48000.0, 1.0, 43);
    CHECK(a != c);   // the seed is what varies a note's burst
    std::uint64_t s1 = 5, s2 = 5;
    CHECK(burst_noise(s1) == burst_noise(s2));
}

void tuning_solves_exact_delay() {
    for (double rate : kRates)
        for (double hz : {82.41, 440.0, 1318.5}) {
            LoopTuning t;
            CHECK(solve_tuning(hz, rate, t));
            CHECK(std::fabs(double(t.m) + 1.0 + t.delay - rate / hz) < 1e-6);
            CHECK(t.delay >= 0.4 && t.delay < 1.6);
        }
    LoopTuning t;
    CHECK(!solve_tuning(20000.0, 44100.0, t));
}

void pitch_and_decay_hold_across_rates() {
    for (double hz : {82.41, 196.0, 659.26}) {
        StringSpec s;
        s.hz = hz;
        s.t60_s = 1.5;
        s.brightness = 0.6;
        double t60s[3];
        for (int r = 0; r < 3; ++r) {
            const auto x = render(s, kRates[r], 2.5);
            CHECK(!x.empty());
            if (x.empty()) return;
            const double f = peak_hz(x, hz, kRates[r]);
            const double dc = cents(f, hz);
            if (std::fabs(dc) > 1.0) std::fprintf(stderr, "  %g Hz at %g: %+.3f cents\n", hz, kRates[r], dc);
            CHECK(std::fabs(dc) <= 1.0);
            t60s[r] = t60_at(x, hz, kRates[r]);
            if (std::fabs(t60s[r] / s.t60_s - 1.0) > 0.05)
                std::fprintf(stderr, "  %g Hz at %g: T60 %.3f s\n", hz, kRates[r], t60s[r]);
            CHECK(std::fabs(t60s[r] / s.t60_s - 1.0) <= 0.05);
        }
        CHECK(std::fabs(t60s[0] / t60s[2] - 1.0) <= 0.05);
    }
}

// The layer's palm mute is the open decay divided by five (gl_synth); the
// gate asks for at least three.
void palm_mute_is_shorter() {
    StringSpec open;
    open.hz = 82.41;
    open.t60_s = 1.5;
    StringSpec palm = open;
    palm.t60_s = open.t60_s / 5.0;
    palm.brightness = 0.1;
    const double a = t60_at(render(open, 48000.0, 2.5), open.hz, 48000.0);
    const double b = t60_at(render(palm, 48000.0, 2.5), palm.hz, 48000.0);
    CHECK(b > 0.0 && a / b >= 3.0);
}

void refuses_what_it_cannot_play() {
    PluckString p;
    StringSpec s;
    s.t60_s = 0.0;
    CHECK(!p.start(s, 48000.0, 1));
    s = StringSpec{};
    s.hz = std::nan("");
    CHECK(!p.start(s, 48000.0, 1));
}

}  // namespace

int main() {
    bit_identical_twice();
    tuning_solves_exact_delay();
    pitch_and_decay_hold_across_rates();
    palm_mute_is_shorter();
    refuses_what_it_cannot_play();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
