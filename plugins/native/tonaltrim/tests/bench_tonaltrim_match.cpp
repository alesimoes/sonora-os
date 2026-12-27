// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ADR-0011 §3.5 CPU measurement of Match mode (plan tonaltrim.match_mode):
// per 128-sample stereo block at 48 kHz, 60 s of pink noise plus a gliding
// tone, single thread, through the processor (the amortised analysis, gain,
// FIR design and kernel install all land inside process()). A tool, not a
// test: wall-clock figures depend on the machine, so ctest runs it only with
// --smoke (3 s, no timing bar); --mix is `match_band` Mix, the 5103-point grid.
// Otherwise the figures go in the PR with the CPU model.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "signals.h"
#include "sonora/native/tonaltrim.h"

using namespace sonora::native;
using namespace sonora::native::tonaltrim_params;
using namespace tt_test;

namespace {
// 600 log-spaced points over 80 Hz .. 6 kHz (20 Hz .. 20 kHz on the mix): a 4 dB/oct
// tilt so the correction is large and every FIR redesign does real work.
std::string target_json(double low, double high) {
    std::string hz = "[", db = "[", w = "[";
    for (int i = 0; i < 600; ++i) {
        const double f = low * std::pow(high / low, i / 599.0);
        const char* sep = i ? "," : "";
        char b[64];
        std::snprintf(b, sizeof b, "%.6f", f);
        hz += sep + std::string(b);
        std::snprintf(b, sizeof b, "%.6f", 4.0 * std::log2(f / 1000.0));
        db += sep + std::string(b);
        w += sep + std::string("1");
    }
    return "{\"bands_hz\":" + hz + "],\"db\":" + db + "],\"weight\":" + w + "]}";
}
}  // namespace

int main(int argc, char** argv) {
    bool smoke = false, mix = false;
    for (int i = 1; i < argc; ++i) {
        smoke = smoke || std::strcmp(argv[i], "--smoke") == 0;
        mix = mix || std::strcmp(argv[i], "--mix") == 0;
    }
    const double rate = 48000.0, seconds = smoke ? 3.0 : 60.0;
    const std::uint32_t block = 128;
    const std::size_t n = static_cast<std::size_t>(seconds * rate) / block * block;
    Stereo in(n), out(n);
    Pink pl(1), pr(2);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = i / rate;
        const double tone = 0.2 * std::sin(2 * kPi * (800.0 + 600.0 * std::sin(0.3 * t)) * t);
        in.l[i] = static_cast<float>(pl.next() + tone);
        in.r[i] = static_cast<float>(pr.next() + 0.5 * tone);
    }
    const auto dir = std::filesystem::temp_directory_path() / "bench_tonaltrim_match";
    std::filesystem::create_directories(dir);
    const std::string file = (dir / "target.json").string();
    std::ofstream(file, std::ios::binary) << (mix ? target_json(20.0, 20000.0) : target_json(80.0, 6000.0));

    auto p = make_tonaltrim();
    p->set_param(kMode, 1.0f);
    p->set_param(kMatchDepth, 100.0f);
    p->set_param(kMatchBand, mix ? 1.0f : 0.0f);
    // The longest learning: the measurement is never held within the run, so
    // every block carries the analysis and, from 8 s on, a redesign every 2 s.
    p->set_param(kMatchAverage, 600.0f);
    p->set_param(kTarget, 3.0f);
    std::string err;
    if (!p->files()->load(0, file, err)) {
        std::fprintf(stderr, "load: %s\n", err.c_str());
        return 1;
    }
    if (!p->prepare(rate, block, 2)) return 1;
    const Transport tr;
    std::vector<double> us;
    us.reserve(n / block);
    for (std::size_t at = 0; at + block <= n; at += block) {
        const float* i2[2] = {in.l.data() + at, in.r.data() + at};
        float* o2[2] = {out.l.data() + at, out.r.data() + at};
        const AudioBuffers io{i2, o2, nullptr, 2, 0, block};
        const auto t0 = std::chrono::steady_clock::now();
        p->process(io, nullptr, 0, tr);
        const auto t1 = std::chrono::steady_clock::now();
        us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }
    std::vector<double> sorted = us;
    std::sort(sorted.begin(), sorted.end());
    double sum = 0.0;
    for (double v : us) sum += v;
    std::printf("Match, band %s (%u taps latency/2 = %u): %zu blocks of %u, mean %.1f us, p99.9 %.1f us, max %.1f us "
                "(class C: p99.9 <= 150, max <= 300)\n",
                mix ? "Mix" : "Guitar", p->latency() * 2, p->latency(), us.size(), block, sum / us.size(),
                sorted[static_cast<std::size_t>(0.999 * (sorted.size() - 1))], sorted.back());
    return 0;
}
