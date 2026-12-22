// SPDX-License-Identifier: GPL-3.0-or-later
//
// A singer entering after a long gap (ADR-0356 decision 1, the level match;
// section 11, the Modern paths): the Track Finisher, Modern, role Vocal
// lead, descriptor defaults, renders a vocal stem's bleed (pink noise at
// -58 dBFS) and then a phrase (onset_signals.h). The loss is the output's
// integrated loudness minus the input's (BS.1770), the whole signal.
//   1. the phrase after 12 s of bleed loses no more than 4 LU when it lasts
//      0.6 s and no more than 3 LU when it lasts 2, 5 or 10 s. Before the
//      fix the trackers learnt the bleed (the level match steered to the
//      gain that the paths' doubling of the bleed asked, -6 dB) and the
//      phrase started 6-8 dB down and recovered at 1 dB a second;
//   2. the phrase alone is within 1 LU of its input;
//   3. steady pink noise at -22, -32 and -42 LUFS stays within 0.5 LU
//      (after 10 s, once the level match has settled).
// Prints every figure, so a run is also the measurement.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "check.h"
#include "classic_render.h"
#include "onset_signals.h"
#include "sonora/finisher/processor.h"

namespace {

namespace fin = sonora::finisher;
using classic_test::Planar;

void set(sonora::native::Processor& p, const char* id, float v) {
    const auto& d = p.descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (std::string(id) == d.params[i].id) p.set_param(i, v);
}

// From `skip_s` on: the steady state, past the 3 s windows' fill.
double loss(const std::vector<float>& x, double skip_s = 0.0) {
    auto p = fin::make_processor(fin::Variant::Track);
    set(*p, "engine", 1.0f);
    set(*p, "role", 1.0f);  // Vocal lead
    set(*p, "learn_taste", 0.0f);
    const Planar y = classic_test::render(*p, Planar{x});
    if (y.empty()) return -999.0;
    const auto skip = static_cast<std::size_t>(skip_s * classic_test::kRate);
    const std::vector<float> xs(x.begin() + skip, x.end()), ys(y[0].begin() + skip, y[0].end());
    return onset_test::integrated_lufs(ys) - onset_test::integrated_lufs(xs);
}

int test_phrase_after_bleed() {
    struct Case {
        double phrase_s, floor_lu;
    };
    const Case cases[] = {{0.6, -4.0}, {2.0, -3.0}, {5.0, -3.0}, {10.0, -3.0}};
    // Every case printed before any is judged: the table is the measurement.
    bool ok = true;
    for (const Case& c : cases) {
        const double l = loss(onset_test::bleed_then_phrase(12.0, c.phrase_s));
        std::printf("bleed 12 s + phrase %4.1f s: loss %+.2f LU (bar %+.1f)\n", c.phrase_s, l, c.floor_lu);
        ok = ok && l >= c.floor_lu;
    }
    CHECK(ok);
    return 0;
}

int test_phrase_alone() {
    const std::vector<float> x = onset_test::phrase(10.0, -16.0);
    const double l = loss(x);
    std::printf("phrase alone 10 s: loss %+.2f LU\n", l);
    CHECK(std::fabs(l) <= 1.0);
    return 0;
}

int test_pink_levels() {
    bool ok = true;
    for (double target : {-22.0, -32.0, -42.0}) {
        std::vector<float> x = onset_test::pink(20.0, -20.0, 3);
        const double k = std::pow(10.0, (target - onset_test::integrated_lufs(x)) / 20.0);
        for (float& s : x) s = static_cast<float>(k * s);
        // Judged after 10 s: under the paths' thresholds the paths double
        // the pink (+6 dB), and the level match takes that back at its
        // 1 dB/s once its 3 s window has filled.
        const double l = loss(x, 10.0);
        std::printf("pink %.0f LUFS: loss %+.2f LU after 10 s, %+.2f LU whole\n", target, l, loss(x));
        ok = ok && std::fabs(l) <= 0.5;
    }
    CHECK(ok);
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += test_phrase_after_bleed();
    failures += test_phrase_alone();
    failures += test_pink_levels();
    if (failures == 0) std::printf("native_finisher_onset_after_bleed: ok\n");
    return failures == 0 ? 0 : 1;
}
