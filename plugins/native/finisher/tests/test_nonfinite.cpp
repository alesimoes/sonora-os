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

int test_dynamics_recovers() {
    for (double bad : {kNan, kInf, -kInf}) {
        fin::Dynamics d;
        CHECK(d.prepare(kFs, 1));
        fin::DynamicsSpec spec;
        spec.threshold_db = 2.0;
        spec.ratio = 3.0;
        d.set(spec, 1.0);
        std::vector<double> x(static_cast<std::size_t>(4.0 * kFs));
        for (std::size_t i = 0; i < x.size(); ++i) x[i] = sine(i, 0.3);
        x[1000] = bad;
        // The bad sample itself passes through (the caller's to fix); what
        // matters is that the detector hears the tone again soon after:
        // from 2 blocks on, no output sample may be non-finite.
        std::size_t nonfinite_after = 0;
        for (std::size_t done = 0; done < x.size(); done += 128) {
            double* row[1] = {x.data() + done};
            d.process(row, 128);
            if (done < 1000 + 2 * 128) continue;
            for (std::size_t i = done; i < done + 128; ++i)
                if (!std::isfinite(x[i])) ++nonfinite_after;
        }
        std::printf("bad sample %g: %zu non-finite output samples after it, reduction %.3f dB\n", bad,
                    nonfinite_after, d.reduction_db());
        CHECK(nonfinite_after == 0);
        CHECK(std::isfinite(d.reduction_db()));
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
