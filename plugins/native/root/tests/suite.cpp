// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Root under the common harness checks: exact latency, non-finite input,
// reset, denormals, zipper, golden, CPU. What it does to a sound is
// test_root.cpp.
#include "sonora/measure/measure.h"
#include "sonora/native/root.h"

namespace sonora::native::suites {

measure::Config root_golden_config() { return {{"note", 100.0f}, {"tail_mode", 1.0f}, {"tail_amount", -6.0f}}; }

int root(const measure::Args& args) {
    measure::Suite s("root", [] { return make_root(); }, args);
    const measure::Config golden = root_golden_config();
    const measure::Config generate = {{"note", 100.0f}, {"mode", 1.0f}, {"tail_mode", 1.0f}};
    measure::check_latency(s, {{"no note", {}}, {"enhance", golden}, {"generate", generate}});
    measure::check_nonfinite(s, golden);
    measure::check_nonfinite(s, generate);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, golden, " (enhance)");
    measure::check_zipper(s, generate, " (generate)");
    measure::check_golden(s, golden);
    measure::check_cpu(s, golden, "");
    return s.finish();
}

}  // namespace sonora::native::suites
