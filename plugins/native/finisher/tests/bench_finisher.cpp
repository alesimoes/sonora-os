// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ADR-0011 3.5 CPU measurement of the Finisher core: per 128-sample
// block at 48 kHz, a busy signal, single thread, mean, p99.9 and max, for
// every plan, with Tonal Trim's core on the same signal beside it as the
// yardstick. A tool, not a test: wall-clock figures depend on the machine
// and on its load, so ctest runs it only with --smoke (2 s, no bar) to keep
// it building and running; the figures go in the report with the CPU model
// and the load average.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "fin_signals.h"
#include "sonora/finisher/modern/air.h"
#include "sonora/finisher/modern/band_width.h"
#include "sonora/finisher/modern/notes.h"
#include "sonora/tonaltrim/core.h"

using namespace fin_test;

namespace {

struct Stats {
    double mean = 0.0, p50 = 0.0, p99 = 0.0, p999 = 0.0, max = 0.0;
    std::size_t blocks = 0;
};

template <typename Process>
Stats measure(const Stereo& in, std::uint32_t block, Process&& process) {
    Stereo out(in.l.size());
    std::vector<double> us;
    us.reserve(in.l.size() / block);
    for (std::size_t at = 0; at + block <= in.l.size(); at += block) {
        const float* i2[2] = {in.l.data() + at, in.r.data() + at};
        float* o2[2] = {out.l.data() + at, out.r.data() + at};
        const auto t0 = std::chrono::steady_clock::now();
        process(i2, o2, block);
        const auto t1 = std::chrono::steady_clock::now();
        us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }
    Stats s;
    s.blocks = us.size();
    for (double v : us) s.mean += v;
    s.mean /= static_cast<double>(us.size());
    std::sort(us.begin(), us.end());
    const auto at = [&us](double q) { return us[static_cast<std::size_t>(q * static_cast<double>(us.size() - 1))]; };
    s.p50 = at(0.5);
    s.p99 = at(0.99);
    s.p999 = at(0.999);
    s.max = us.back();
    return s;
}

// The class bar is on p99.9 and max. The median and p99 are printed beside
// them because on a machine that is not idle the top of the distribution
// is the scheduler's, and the lower figures still show the code's own cost.
void print(const char* what, const Stats& s, const char* bar) {
    std::printf("%-24s mean %6.1f, p50 %6.1f, p99 %6.1f, p99.9 %7.1f, max %7.1f us  (%s)\n", what, s.mean, s.p50,
                s.p99, s.p999, s.max, bar);
}

}  // namespace

int main(int argc, char** argv) {
    const bool smoke = argc > 1 && std::strcmp(argv[1], "--smoke") == 0;
    const double seconds = smoke ? 2.0 : 60.0;
    // Muffled, leaning, with level steps: every stage has work, and the
    // curves keep moving so the FIRs are redesigned as often as they can be.
    Stereo in = pink_ms(seconds, -14.0);
    muffle(in, 3000.0);
    for (std::size_t i = 0; i < in.l.size(); ++i) {
        const double t = static_cast<double>(i) / kFs;
        const float tone = static_cast<float>(0.05 * std::sin(2 * tt_test::kPi * (800.0 + 600.0 * std::sin(0.3 * t)) * t));
        const float k = (i / 12000) % 3 == 0 ? 2.5f : 1.0f;
        in.l[i] = k * (in.l[i] + tone);
        in.r[i] = 0.7f * k * (in.r[i] + 0.5f * tone);
    }
    fin::Params p;
    p.depth = 1.0;
    p.range_db = 6.0;
    p.open = 1.0;
    p.dynamics = 1.0;
    p.width = 1.0;
    p.ambience = 0.5;
    p.profile = flat_profile();
    p.profile.dynamics.threshold_db = 3.0;
    p.profile.dynamics.ratio = 3.0;

    struct Case {
        const char* name;
        fin::Variant variant;
        fin::Quality quality;
        std::uint32_t channels;
        const char* bar;
    };
    const Case cases[] = {
        {"Finisher Live, stereo", fin::Variant::Master, fin::Quality::Live, 2, "class D: p99.9 <= 400, max <= 800"},
        {"Finisher High, stereo", fin::Variant::Master, fin::Quality::High, 2, "class D: p99.9 <= 400, max <= 800"},
        {"Finisher Track, stereo", fin::Variant::Track, fin::Quality::Live, 2, "class C: p99.9 <= 150, max <= 300"},
        {"Finisher Track, mono", fin::Variant::Track, fin::Quality::Live, 1, "class C: p99.9 <= 150, max <= 300"},
    };
    for (const Case& c : cases) {
        fin::FinisherCore core;
        if (!core.prepare(kFs, c.channels, c.quality, c.variant)) return 1;
        core.set_params(p);
        print(c.name, measure(in, 128, [&](const float* const* i, float* const* o, std::uint32_t n) { core.process(i, o, n); }),
              c.bar);
    }
    // ADR-0356 s.19 (plan 11h 5.5): the Modern tail stages, every section on,
    // the cost added to the core's figure above (copy included).
    namespace fm = fin::modern;
    const auto copy = [](const float* const* i, float* const* o, std::uint32_t n) {
        std::memcpy(o[0], i[0], n * sizeof(float));
        std::memcpy(o[1], i[1], n * sizeof(float));
    };
    fm::AirStage air;
    fm::NotesStage notes;
    fm::BandWidthStage width;
    fm::HighCutStage cut;
    if (!air.prepare(kFs, 2) || !notes.prepare(kFs, 2) || !width.prepare(kFs, 2) || !cut.prepare(kFs, 2)) return 1;
    fm::AirAsk aa;
    aa.db = 3.0f, aa.cut = {17500.0f, fm::HighCutSlope::Db48};
    fm::NotesAsk na;
    for (auto& n : na.notes) n.db = -3.0f;
    print("Air+Notes all on, stereo", measure(in, 128, [&](const float* const* i, float* const* o, std::uint32_t n) {
              copy(i, o, n);
              air.process(o, n, aa);
              notes.process(o, n, na);
          }),
          "s.19 Master tail, on top of the core");
    const fm::WidthAsk wa{110.0f, 400.0f, 130.0f, 95.0f};
    const fm::HighCutAsk ca{9000.0f, fm::HighCutSlope::Db48};
    print("Width+HighCut on, stereo", measure(in, 128, [&](const float* const* i, float* const* o, std::uint32_t n) {
              copy(i, o, n);
              width.process(o, n, wa);
              cut.process(o, n, ca);
          }),
          "s.19 Track tail, on top of the core");
    sonora::tonaltrim::TonalTrimCore yard;
    if (!yard.prepare(kFs, 2, sonora::tonaltrim::Quality::Live)) return 1;
    sonora::tonaltrim::Params tp;
    tp.depth = 1.0;
    tp.mid_side = true;
    yard.set_params(tp);
    print("(Tonal Trim Live M/S)", measure(in, 128, [&](const float* const* i, float* const* o, std::uint32_t n) { yard.process(i, o, n); }),
          "the yardstick, same signal");
    return 0;
}
