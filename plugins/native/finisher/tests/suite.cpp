// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sonora Finisher (the master processor) against its bars, as a host sees
// it: exact latency in both qualities, identity with every amount at 0, the
// Range as a ceiling at the output, the output ceiling, block-size
// independence, the level-matched A/B, and the harness's common checks.
#include <cmath>
#include <string>

#include "sonora/native/finisher.h"
#include "suite_common.h"

namespace sonora::native::suites {

namespace {

using namespace finisher_checks;

const Config kOff = {{"depth", 0.0f},    {"open", 0.0f},    {"dynamics", 0.0f}, {"width", 0.0f},
                     {"ambience", 0.0f}, {"balance", 0.0f}, {"guard", 0.0f}};
const Config kSpectralOnly = {{"depth", 100.0f},  {"open", 0.0f},    {"dynamics", 0.0f}, {"width", 0.0f},
                              {"ambience", 0.0f}, {"balance", 0.0f}, {"guard", 0.0f}};

// Hot programme, every lift engaged: no output sample passes the ceiling.
void output_ceiling(Suite& s) {
    Chans x = measure::noise(kFs, -1.0, settle_seconds() / 2.0, 21);
    for (double ceiling : {-0.3, -3.0}) {
        const Chans y = run(s, {{"depth", 100.0f}, {"range", 6.0f}, {"open", 100.0f},
                                {"ceiling", static_cast<float>(ceiling)}},
                            x);
        const double peak = std::fmax(measure::peak(y[0]), measure::peak(y[1]));
        const double over = measure::to_db(peak) - ceiling;
        s.check_le("ceiling " + std::to_string(ceiling) + " dB, hot white noise: output peak - ceiling", over,
                   s.bar("guard_over_db"), "dB", "peak " + std::to_string(measure::to_db(peak)) + " dBFS");
    }
}

}  // namespace

measure::Config finisher_golden_config() {
    return {{"depth", 100.0f}, {"speed", 2.0f}, {"open", 100.0f}, {"dynamics", 100.0f}, {"width", 100.0f}};
}

int finisher(const measure::Args& args) {
    Suite s("finisher", [] { return make_finisher(); }, args);
    identity(s, kOff);
    range_ceiling(s, kSpectralOnly);
    output_ceiling(s);
    const Config golden = finisher_golden_config();
    Config busy = golden;
    busy.push_back({"match", 1.0f});
    block_independence(s, busy);
    level_match(s, kSpectralOnly);
    measure::check_latency(s, {{"Live", {}}, {"High", {{"quality", 1.0f}}}});
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden);
    measure::check_golden(s, golden);
    measure::check_cpu(s, golden, "");
    // High is the other selectable quality: it is held to the same class.
    Config high = golden;
    high.push_back({"quality", 1.0f});
    measure::check_cpu(s, high, ", High");
    return s.finish();
}

}  // namespace sonora::native::suites
