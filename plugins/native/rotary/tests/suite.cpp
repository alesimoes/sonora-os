// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Rotary against the bars every processor meets (latency, non-finite,
// reset, denormals, zipper, golden, CPU). Its own behaviour is measured by
// dsp_rotary (test_rotary.cpp).
#include "sonora/measure/measure.h"
#include "sonora/native/rotary.h"

namespace sonora::native::suites {

// The golden configuration, shared with the host tests.
measure::Config rotary_golden_config() {
    return {{"speed", 1.0f}, {"balance", 2.0f}, {"distance", 30.0f}, {"width", 80.0f}, {"mix", 100.0f}};
}

int rotary(const measure::Args& args) {
    measure::Suite s("rotary", [] { return make_rotary(); }, args);
    const measure::Config golden = rotary_golden_config();
    const measure::Config slow = {{"speed", 0.0f}, {"mix", 50.0f}};
    measure::check_common(s, golden, {{"dry path, mix 0", {{"mix", 0.0f}}}}, &golden);
    measure::check_zipper(s, slow, " (slow, half mix)");
    return s.finish();
}

}  // namespace sonora::native::suites
