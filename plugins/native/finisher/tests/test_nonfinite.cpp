// SPDX-License-Identifier: GPL-3.0-or-later
//
// Recursive state must not keep a non-finite sample (follow-ups to ADR-0356
// decisions 1 and 10):
//   1. the level match's K-weighting and the compressor's 80 Hz detector
//      recover within a bounded number of samples from one NaN or inf, and
//      the readings stay finite;
//   2. the compressor refuses a channel count it cannot detect on, instead
//      of narrowing it silently.
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "check.h"
#include "fin_signals.h"
#include "sonora/finisher/loudness_match.h"

using namespace fin_test;

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

double sine(std::size_t i, double amp) { return amp * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * i / kFs); }

// Steady 1 kHz at -20 dBFS, one bad sample in the first second, 7 s in all:
// within the 3 s window plus a margin the loudness reads what it read before.
int test_loudness_recovers() {
    for (double bad : {kNan, kInf, -kInf}) {
        fin::ShortTermLoudness m;
        CHECK(m.prepare(kFs, 2));
        const auto n = static_cast<std::size_t>(7.0 * kFs);
        std::vector<float> a(n), b(n);
        for (std::size_t i = 0; i < n; ++i) a[i] = b[i] = static_cast<float>(sine(i, 0.1));
        a[24000] = static_cast<float>(bad);
        const float* ch[2] = {a.data(), b.data()};
        m.process(ch, static_cast<std::uint32_t>(n));
        std::printf("bad sample %g: loudness 6.5 s later %.3f LUFS\n", bad, m.lufs());
        CHECK(std::isfinite(m.lufs()));
        CHECK(std::fabs(m.lufs() + 20.0) < 0.1);
    }
    return 0;
}

// Peak reduction over the last second of a steady tone, with `bad` injected
// at sample 1000 (or nothing, for the reference).
double final_reduction(double bad, bool inject) {
    fin::Dynamics d;
    if (!d.prepare(kFs, 1)) return -1.0;
    fin::DynamicsSpec spec;
    spec.threshold_db = 2.0;
    spec.ratio = 3.0;
    d.set(spec, 1.0);
    std::vector<double> x(static_cast<std::size_t>(4.0 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = sine(i, 0.3);
    if (inject) x[1000] = bad;
    double late = 0.0;
    for (std::size_t done = 0; done < x.size(); done += 128) {
        double* row[1] = {x.data() + done};
        d.process(row, 128);
        const double gr = d.take_peak_reduction_db();
        if (done >= x.size() - 48000) late = std::fmax(late, gr);
    }
    return late;
}

// One bad sample must not blind the detector: 3 s after it, the reduction is
// what the same tone gets without it (kept in the filter state, it read as a
// full-scale burst for ever).
int test_dynamics_recovers() {
    const double clean = final_reduction(0.0, false);
    CHECK(clean >= 0.0 && std::isfinite(clean));
    for (double bad : {kNan, kInf, -kInf}) {
        const double r = final_reduction(bad, true);
        std::printf("bad sample %g: reduction in the last second %.3f dB (clean %.3f dB)\n", bad, r, clean);
        CHECK(std::isfinite(r) && std::fabs(r - clean) < 0.05);
    }
    return 0;
}

int test_channels_refused() {
    fin::Dynamics d;
    CHECK(d.prepare(kFs, 2));
    CHECK(d.prepare(kFs, fin::Dynamics::kMaxChannels));
    CHECK(!d.prepare(kFs, fin::Dynamics::kMaxChannels + 1));
    CHECK(!d.prepare(kFs, 0));
    return 0;
}

}  // namespace

int main() {
    int r = 0;
    r = r != 0 ? r : test_loudness_recovers();
    r = r != 0 ? r : test_dynamics_recovers();
    r = r != 0 ? r : test_channels_refused();
    if (r == 0) std::printf("test_native_finisher_nonfinite: pass\n");
    return r;
}
