// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Track Finisher against its bars, as a host sees it: exact latency,
// identity with every amount at 0, the Range as a ceiling at the output,
// block-size independence, the level-matched A/B, an untouched stereo
// image, and the harness's common checks.
#include <cmath>
#include <string>

#include "sonora/native/finisher_track.h"
#include "suite_common.h"
#include "suite_loudness.h"

namespace sonora::native::suites {

namespace {

using namespace finisher_checks;

const Config kOff = {{"depth", 0.0f}, {"open", 0.0f}, {"dynamics", 0.0f}, {"low_cut", 0.0f}};
// Level match off wherever a test reads the stages' own gain.
const Config kSpectralOnly = {{"depth", 100.0f}, {"open", 0.0f}, {"dynamics", 0.0f}, {"level_match", 0.0f}, {"low_cut", 0.0f}};

// One curve on both channels: a source panned hard left comes out with
// nothing on the right, and a mono source stays mono.
void image(Suite& s) {
    Chans x = measure::noise(kFs, -12.0, 3.0, 31);
    std::fill(x[1].begin(), x[1].end(), 0.0f);
    const Chans y = run(s, {{"depth", 100.0f}}, x);
    s.check_le("hard-left source: peak of the right output", measure::peak(y[1]), 0.0, "abs");
    Chans m = measure::noise(kFs, -12.0, 3.0, 33);
    m[1] = m[0];
    const Chans ym = run(s, {{"depth", 100.0f}}, m);
    double worst = 0.0;
    for (std::size_t i = 0; i < ym[0].size(); ++i)
        worst = std::fmax(worst, std::fabs(static_cast<double>(ym[0][i]) - ym[1][i]));
    s.check_le("mono source: |left - right| of the output", worst, 0.0, "abs");
}

}  // namespace

measure::Config finisher_track_golden_config() {
    // Profile 3: Bass (the limits and the heavier compressor are in play).
    return {{"depth", 100.0f}, {"speed", 2.0f}, {"open", 100.0f}, {"dynamics", 100.0f}, {"profile", 3.0f}};
}

int finisher_track(const measure::Args& args) {
    Suite s("finisher_track", [] { return make_finisher_track(); }, args);
    identity(s, kOff);
    range_ceiling(s, kSpectralOnly);
    image(s);
    const Config golden = finisher_track_golden_config();
    Config busy = golden;
    busy.push_back({"match", 1.0f});
    block_independence(s, busy);
    level_match(s, kSpectralOnly);
    loudness_in_out(s, {}, "defaults, ");
    loudness_in_out(s, golden, "golden settings, ");
    measure::check_latency(s, {{"default", {}}, {"bass profile", {{"profile", 3.0f}}}});
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden);
    measure::check_golden(s, golden);
    measure::check_cpu(s, golden, "");
    // The low guard's worst case (ADR-0356 section 9).
    measure::check_cpu(s, {{"depth", 100.0f}, {"range", 6.0f}, {"profile", 3.0f}}, ", Amount 100 Range 6 Bass");
    return s.finish();
}

}  // namespace sonora::native::suites
