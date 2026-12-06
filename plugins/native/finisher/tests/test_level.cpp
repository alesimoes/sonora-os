// SPDX-License-Identifier: GPL-3.0-or-later
//
// The level match's gain computer on its own (ADR-0356 decision 1; the
// processor and the per-profile loudness bars are in the harness suite):
//   1. a chain that does nothing reads exactly 0 dB: gain 1.0, bit for bit;
//   2. a chain 3 dB quieter is lifted by 3 dB, at no more than 1 dB per
//      second, and one 10 dB quieter stops at the +6 dB clamp (and the same
//      the other way);
//   3. under -60 LUFS the gain is held, not steered by noise floors;
//   4. the gain is a function of the samples, not of the host's block;
//   5. the K-weighted short-term estimate is calibrated as BS.1770 is: a
//      997 Hz sine of 0 dBFS peak in one channel reads -3.01 LUFS, so a
//      pair at -20 dBFS peak reads -20.0.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "check.h"
#include "sonora/finisher/loudness_match.h"

namespace {

namespace fin = sonora::finisher;
constexpr double kFs = 48000.0;
constexpr std::uint32_t kDelay = 100;
using Chans = std::vector<std::vector<float>>;

Chans white(double amplitude, double seconds, std::uint32_t seed) {
    const auto n = static_cast<std::size_t>(seconds * kFs);
    Chans x(2, std::vector<float>(n));
    std::uint32_t s = seed;
    for (auto& ch : x)
        for (float& v : ch) {
            s = s * 1664525u + 1013904223u;
            v = static_cast<float>(amplitude * ((s >> 8) * (1.0 / 8388608.0) - 1.0));
        }
    return x;
}

// `x` scaled and delayed, as a chain with that gain and latency returns it.
Chans chain(const Chans& x, double gain_db) {
    Chans y = x;
    const double k = std::pow(10.0, gain_db / 20.0);
    for (std::size_t c = 0; c < x.size(); ++c)
        for (std::size_t i = 0; i < x[c].size(); ++i)
            y[c][i] = i >= kDelay ? static_cast<float>(k * x[c][i - kDelay]) : 0.0f;
    return y;
}

struct Run {
    std::vector<float> gain;
    double final_db = 0.0;
};

Run run(const Chans& dry, const Chans& wet, std::uint32_t block) {
    fin::LoudnessMatch m;
    Run r;
    if (!m.prepare(kFs, 2, block, kDelay)) std::abort();
    for (std::size_t at = 0; at < dry[0].size(); at += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, dry[0].size() - at));
        const float* d[2] = {dry[0].data() + at, dry[1].data() + at};
        const float* w[2] = {wet[0].data() + at, wet[1].data() + at};
        m.process(d, w, n);
        r.gain.insert(r.gain.end(), m.gains(), m.gains() + n);
    }
    r.final_db = m.gain_db();
    return r;
}

int test_identity() {
    const Chans x = white(0.1, 6.0, 5);
    const Run r = run(x, chain(x, 0.0), 128);
    for (float g : r.gain) CHECK(g == 1.0f);
    CHECK(r.final_db == 0.0);
    return 0;
}

int test_follows_and_clamps() {
    const Chans x = white(0.1, 16.0, 6);
    for (double db : {-3.0, 3.0, -10.0, 10.0}) {
        const Run r = run(x, chain(x, db), 128);
        const double want = std::fmax(-6.0, std::fmin(6.0, -db));
        // Measured over one 64-sample grid step, the unit the gain moves in:
        // sample to sample the float gain is quantised to 6e-8, which is 5 %
        // of a 1 dB/s step. The bar is the same.
        constexpr std::size_t kStep = fin::LoudnessMatch::kGrid;
        double worst_slope = 0.0;
        for (std::size_t i = kStep; i < r.gain.size(); ++i)
            worst_slope = std::fmax(worst_slope, std::fabs(20.0 * std::log10(static_cast<double>(r.gain[i]) / r.gain[i - kStep])) / kStep);
        std::printf("chain %+.0f dB: gain %.3f dB (wants %+.1f), steepest %.3f dB/s\n", db, r.final_db, want,
                    worst_slope * kFs);
        CHECK_LE(std::fabs(r.final_db - want), 0.06, "settled gain against the chain's loss");
        CHECK_LE(worst_slope * kFs, 1.0 + 0.02, "slew, dB per second");
    }
    return 0;
}

int test_gate() {
    const Chans x = white(1e-4, 8.0, 7);  // about -80 dBFS
    const Run r = run(x, chain(x, -6.0), 128);
    CHECK(r.final_db == 0.0);
    for (float g : r.gain) CHECK(g == 1.0f);
    return 0;
}

int test_block_independent() {
    const Chans x = white(0.1, 6.0, 8);
    const Chans y = chain(x, -4.0);
    const Run ref = run(x, y, 128);
    for (std::uint32_t block : {1u, 7u, 64u, 1000u}) {
        const Run r = run(x, y, block);
        CHECK(r.gain.size() == ref.gain.size());
        for (std::size_t i = 0; i < ref.gain.size(); ++i) CHECK(r.gain[i] == ref.gain[i]);
    }
    return 0;
}

int test_calibration() {
    fin::ShortTermLoudness m;
    CHECK(m.prepare(kFs, 2));
    const auto n = static_cast<std::size_t>(4.0 * kFs);
    Chans s(2, std::vector<float>(n));
    for (std::size_t i = 0; i < n; ++i)
        s[0][i] = s[1][i] = static_cast<float>(0.1 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / kFs));
    const float* ch[2] = {s[0].data(), s[1].data()};
    m.process(ch, static_cast<std::uint32_t>(n));
    // Mean square 0.005 per channel, two channels: 10 log10(0.01) = -20 dB,
    // and the K-weighting's +0.691 dB at 1 kHz cancels the -0.691 offset.
    std::printf("1 kHz sine at -20 dBFS peak, stereo: %.2f LUFS\n", m.lufs());
    CHECK_LE(std::fabs(m.lufs() + 20.0), 0.05, "short-term loudness against BS.1770's definition");
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_identity();
    r = r != 0 ? r : test_follows_and_clamps();
    r = r != 0 ? r : test_gate();
    r = r != 0 ? r : test_block_independent();
    r = r != 0 ? r : test_calibration();
    if (r == 0) std::printf("test_native_finisher_level: pass\n");
    return r;
}
