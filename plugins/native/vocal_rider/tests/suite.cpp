// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Vocal Rider under the common harness checks: latency, non-finite input,
// reset, denormals, zipper, golden, CPU. What it does to a voice is
// test_vocal_rider.cpp.
#include "sonora/measure/measure.h"
#include "sonora/native/vocal_rider.h"

namespace sonora::native::suites {

// Fast and wide, so the half-second golden signal moves the fader.
measure::Config vocal_rider_golden_config() {
    return {{"target", -24.0f}, {"range_min", -12.0f}, {"range_max", 12.0f}, {"attack", 1.0f}, {"idle_level", -50.0f}};
}

int vocal_rider(const measure::Args& args) {
    measure::Suite s("vocal_rider", [] { return make_vocal_rider(); }, args);
    const measure::Config golden = vocal_rider_golden_config();
    // The -6 dBFS tone reads -9: a target near it keeps both range limits in play.
    const measure::Config zipper = {{"target", -9.0f}, {"attack", 1.0f}};
    measure::check_common(s, golden, {{"slow", {}}, {"fast", {{"attack", 1.0f}}}}, &zipper);
    return s.finish();
}

}  // namespace sonora::native::suites
