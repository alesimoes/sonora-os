// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Bass Mono, slope 4 "Clean" (ADR-0382 amendment 3): the side stays in
// phase with the mid, the hard-panned leak is small, no notch for any pair of
// widths, and the descriptor takes the fifth choice. The kernel tests drive
// SideCrossover in double precision, so what they print is the kernel's own
// phase and gain at 44.1 / 48 / 96 kHz, not the plugin's float path.
//
//   test_dsp_bass_mono_phase
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <vector>

#include "sonora/native/bass_mono.h"
#include "sonora/native/side_crossover.h"

namespace {

using namespace sonora::native;
namespace bm = sonora::native::bass_mono;
using Cx = std::complex<double>;

constexpr double kPi = 3.14159265358979323846;
int g_failed = 0;

#define CHECK(cond, ...)                                                         \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                          \
            ++g_failed;                                                          \
        }                                                                        \
    } while (0)

double db(double x) { return 20.0 * std::log10(x); }

// S'/S of the shaped side (wl * low + wh * high) for a sine at hz: the
// complex gain at hz from a correlation over a whole number of cycles, taken
// after the crossover has settled (40 time constants of the corner).
Cx side_gain(std::uint32_t slope, double fc, double fs, double hz, double wl, double wh) {
    bm::SideCrossover x;
    x.set_slope(slope);
    x.set_freq(fc, fs);
    x.reset();
    const auto settle = static_cast<std::size_t>(40.0 / (2.0 * kPi * fc) * fs) + 1;
    const auto cycles = std::max<std::size_t>(10, static_cast<std::size_t>(hz * 0.2));
    const auto n = static_cast<std::size_t>(std::llround(static_cast<double>(cycles) * fs / hz));
    const double w = 2.0 * kPi * hz / fs;
    Cx num(0.0, 0.0), den(0.0, 0.0);
    for (std::size_t i = 0; i < settle + n; ++i) {
        const double in = std::sin(w * static_cast<double>(i));
        double lo = 0.0, hi = 0.0;
        x.tick(in, lo, hi);
        if (i < settle) continue;
        const Cx e = std::polar(1.0, -w * static_cast<double>(i));
        num += (wl * lo + wh * hi) * e;
        den += in * e;
    }
    return num / den;
}

double deg(const Cx& c) { return std::arg(c) * 180.0 / kPi; }

// 1: phase of S' against S at 4 and 10 corners; also the slope-1 figure the
// slope replaces, printed for the record (the PR body quotes both).
void test_clean_phase_4fc_10fc() {
    const std::pair<double, double> widths[] = {{0.0, 1.0}, {0.15, 1.0}, {0.5, 1.0}, {0.15, 2.0}};
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        for (double fc : {46.0, 110.0, 250.0}) {
            for (const auto& w : widths) {
                const double p4 = deg(side_gain(4, fc, fs, 4.0 * fc, w.first, w.second));
                const double p10 = deg(side_gain(4, fc, fs, 10.0 * fc, w.first, w.second));
                CHECK(std::fabs(p4) <= 2.0, "fs %g fc %g widths %g/%g: %.2f deg at 4 fc", fs, fc, w.first, w.second, p4);
                CHECK(std::fabs(p10) <= 0.5, "fs %g fc %g widths %g/%g: %.2f deg at 10 fc", fs, fc, w.first, w.second, p10);
            }
        }
        const double c4 = deg(side_gain(4, 110.0, fs, 440.0, 0.15, 1.0)), c10 = deg(side_gain(4, 110.0, fs, 1100.0, 0.15, 1.0));
        const double o4 = deg(side_gain(1, 110.0, fs, 440.0, 0.15, 1.0)), o10 = deg(side_gain(1, 110.0, fs, 1100.0, 0.15, 1.0));
        std::printf("phase fs %g fc 110 wL 15%% wH 100%%: slope 4 %.2f / %.2f deg, slope 1 %.2f / %.2f deg (4 fc / 10 fc)\n", fs,
                    c4, c10, o4, o10);
        CHECK(std::fabs(o4) > 20.0, "slope 1 should still lead (%.1f deg): the test would prove nothing", o4);
    }
}

// 3: the gain stays between the two widths (plus the stated 1.25 dB peak,
// scaled by how far apart the widths are), 0.05 to 20 corners.
void test_clean_no_notch_all_widths() {
    const double fs = 48000.0, fc = 110.0;
    std::vector<std::pair<double, double>> pairs;
    for (double wl : {0.0, 0.05, 0.15, 0.5, 0.9, 0.999})
        for (double wh : {1.0, 1.5, 2.0}) pairs.push_back({wl, wh});
    pairs.push_back({1.0, 2.0});
    for (const auto& w : pairs) {
        const double lo = std::min(w.first, w.second), hi = std::max(w.first, w.second);
        const double ceil_db = 1.25 * (1.0 - w.first / w.second);
        for (int k = 0; k <= 24; ++k) {
            const double x = 0.05 * std::pow(400.0, k / 24.0);
            const double g = std::abs(side_gain(4, fc, fs, x * fc, w.first, w.second));
            if (lo > 0.0) CHECK(db(g / lo) >= -0.3, "widths %g/%g at %g fc: %.2f dB under the lower width", w.first, w.second, x, db(g / lo));
            CHECK(db(g / hi) <= ceil_db + 0.3, "widths %g/%g at %g fc: %.2f dB over the upper (cap %.2f)", w.first, w.second, x,
                  db(g / hi), ceil_db);
        }
    }
}

// Process one side-free-of-mid hard-left tone through the plugin; the right
// output's level against the input's, in dB.
double leak_db(double hz) {
    auto p = make_bass_mono();
    p->set_param(bm::kFreq, 110.0f);
    p->set_param(bm::kSlope, 4.0f);
    p->set_param(bm::kWidthLow, 15.0f);
    p->set_param(bm::kWidthHigh, 100.0f);
    p->prepare(48000.0, 512, 2);
    const std::size_t total = 48000;
    std::vector<float> l(total), r(total, 0.0f), ol(total), orr(total);
    for (std::size_t i = 0; i < total; ++i) l[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * hz * static_cast<double>(i) / 48000.0));
    for (std::size_t pos = 0; pos < total; pos += 512) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(512, total - pos));
        const float* in[2] = {l.data() + pos, r.data() + pos};
        float* out[2] = {ol.data() + pos, orr.data() + pos};
        p->process(AudioBuffers{in, out, nullptr, 2, 0, n}, nullptr, 0, Transport{});
    }
    double acc = 0.0;
    for (std::size_t i = total / 2; i < total; ++i) acc += static_cast<double>(orr[i]) * orr[i];
    return db(std::sqrt(acc / static_cast<double>(total / 2)) / (0.5 / std::sqrt(2.0)));
}

// 2: a hard-left source leaks into the right channel by no more than the
// analytic -30 / -42 / -53 / -65 dB (1 dB of room for float and the warp).
void test_clean_hard_panned_leak() {
    const double hz[] = {400.0, 800.0, 1500.0, 3000.0};
    const double bar[] = {-29.0, -41.0, -52.0, -64.0};
    for (int i = 0; i < 4; ++i) {
        const double got = leak_db(hz[i]);
        std::printf("leak fc 110 slope 4 at %g Hz: %.1f dB\n", hz[i], got);
        CHECK(got <= bar[i], "leak at %g Hz: %.1f dB, bar %.0f", hz[i], got, bar[i]);
    }
}

// 4: the legs sum to exactly one at every slope-4 sample, the plugin reports
// latency 0, and its output has no delay against the input (a 100 %/100 %
// copy is bit exact: test_bass_mono.cpp covers every slope).
void test_clean_legs_and_latency() {
    bm::SideCrossover x;
    x.set_slope(4);
    x.set_freq(110.0, 48000.0);
    double worst = 0.0;
    for (int i = 0; i < 4800; ++i) {
        const double in = std::sin(0.01 * i) + 0.3 * std::sin(1.3 * i);
        double lo = 0.0, hi = 0.0;
        x.tick(in, lo, hi);
        worst = std::max(worst, std::fabs(lo + hi - in));
    }
    CHECK(worst <= 1e-12, "legs sum off by %g", worst);
    auto p = make_bass_mono();
    p->set_param(bm::kSlope, 4.0f);
    p->prepare(48000.0, 512, 2);
    CHECK(p->latency() == 0, "latency %u", p->latency());
}

// 7: the descriptor and the clamp.
void test_clean_params() {
    auto p = make_bass_mono();
    const ParamInfo& s = p->descriptor().params[bm::kSlope];
    CHECK(s.max == 4.0f && s.min == 0.0f && s.def == 1.0f && s.choice_count == bm::kSlopeCount && bm::kSlopeCount == 5,
          "slope range %g..%g default %g", s.min, s.max, s.def);
    CHECK(p->param(bm::kSlope) == 1.0f, "default stays 12 dB/oct");
    p->set_param(bm::kSlope, 4.0f);
    CHECK(p->param(bm::kSlope) == 4.0f, "4 is kept");
    p->set_param(bm::kSlope, 5.0f);
    CHECK(p->param(bm::kSlope) == 4.0f, "5 clamps to 4");
}

}  // namespace

int main() {
    test_clean_phase_4fc_10fc();
    test_clean_hard_panned_leak();
    test_clean_no_notch_all_widths();
    test_clean_legs_and_latency();
    test_clean_params();
    if (g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("dsp_bass_mono_phase: all checks passed\n");
    return 0;
}
