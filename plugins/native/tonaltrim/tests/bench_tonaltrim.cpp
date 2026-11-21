// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ADR-0011 §3.5 CPU measurement: per 128-sample stereo block at 48 kHz,
// 60 s of a busy signal, single thread, p99.9 and max, Live and High.
// A tool, not a test: wall-clock figures depend on the machine, so ctest
// runs it only with --smoke (2 s, no timing bar) to keep it building and
// running; the figures go in the PR with the CPU model.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "signals.h"

using namespace sonora::tonaltrim;
using namespace tt_test;

int main(int argc, char** argv) {
    const bool smoke = argc > 1 && std::strcmp(argv[1], "--smoke") == 0;
    const double rate = 48000.0, seconds = smoke ? 2.0 : 60.0;
    const std::uint32_t block = 128;
    const std::size_t n = static_cast<std::size_t>(seconds * rate);
    Stereo in(n), out(n);
    Pink pl(1), pr(2);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = i / rate;
        const double tone = 0.2 * std::sin(2 * kPi * (800.0 + 600.0 * std::sin(0.3 * t)) * t);
        in.l[i] = static_cast<float>(pl.next() + tone);
        in.r[i] = static_cast<float>(pr.next() + 0.5 * tone);
    }
    for (Quality q : {Quality::Live, Quality::High}) {
        for (bool ms : {false, true}) {
            TonalTrimCore core;
            if (!core.prepare(rate, 2, q)) return 1;
            Params p;
            p.depth = 1.0;
            p.mid_side = ms;
            core.set_params(p);
            std::vector<double> us;
            us.reserve(n / block);
            for (std::size_t at = 0; at + block <= n; at += block) {
                const float* i2[2] = {in.l.data() + at, in.r.data() + at};
                float* o2[2] = {out.l.data() + at, out.r.data() + at};
                const auto t0 = std::chrono::steady_clock::now();
                core.process(i2, o2, block);
                const auto t1 = std::chrono::steady_clock::now();
                us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
            }
            std::vector<double> sorted = us;
            std::sort(sorted.begin(), sorted.end());
            const double p999 = sorted[static_cast<std::size_t>(0.999 * (sorted.size() - 1))];
            const double mean = [&] {
                double s = 0.0;
                for (double v : us) s += v;
                return s / us.size();
            }();
            std::printf("%s %s: %zu blocks of %u, mean %.1f us, p99.9 %.1f us, max %.1f us "
                        "(class C: p99.9 <= 150, max <= 300)\n",
                        q == Quality::High ? "High" : "Live", ms ? "M/S   " : "linked", us.size(), block, mean,
                        p999, sorted.back());
        }
    }
    return 0;
}
