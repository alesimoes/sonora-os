// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Exciter under the common harness checks: exact latency at every quality
// and rate, non-finite input, reset, denormals, zipper, golden, CPU. What it
// does to a sound is test_exciter.cpp.
#include "sonora/measure/measure.h"
#include "sonora/native/exciter.h"

namespace sonora::native::suites {

measure::Config exciter_golden_config() {
    return {{"high_tune", 2000.0f}, {"high_drive", 70.0f}, {"high_mix", 60.0f},
            {"low_tune", 100.0f},   {"low_drive", 60.0f},  {"low_mix", 50.0f}, {"quality", 1.0f}};
}

int exciter(const measure::Args& args) {
    measure::Suite s("exciter", [] { return make_exciter(); }, args);
    const measure::Config golden = exciter_golden_config();
    const measure::Config zipper = {{"low_tune", 100.0f}, {"low_drive", 30.0f}, {"low_mix", 100.0f}};
    measure::check_common(s, golden,
                          {{"default", {}}, {"eco", {{"quality", 0.0f}}}, {"standard", {{"quality", 1.0f}}},
                           {"high", {{"quality", 2.0f}}}},
                          &zipper);
    return s.finish();
}

}  // namespace sonora::native::suites
