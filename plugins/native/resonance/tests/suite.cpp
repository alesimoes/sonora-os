// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Resonance under the common harness checks: exact latency in every stereo
// mode and at every rate, non-finite input, reset, denormals, zipper, golden,
// CPU. What it does to a sound is test_resonance.cpp and
// test_resonance_stereo.cpp.
#include "sonora/measure/measure.h"
#include "sonora/native/resonance.h"

namespace sonora::native::suites {

// Fast and deep, so the half-second golden signal is worked on.
measure::Config resonance_golden_config() {
    return {{"depth", 100.0f}, {"detect", 2.0f}, {"max_cut", 18.0f}, {"attack", 5.0f}, {"release", 40.0f}, {"low", 200.0f}};
}

int resonance(const measure::Args& args) {
    measure::Suite s("resonance", [] { return make_resonance(); }, args);
    const measure::Config golden = resonance_golden_config();
    // The zipper tone is 100 Hz: in range, so every control has a cut to move.
    const measure::Config zipper = {{"depth", 100.0f}, {"low", 20.0f}};
    measure::check_common(s, golden, {{"default", {}}, {"mid/side", {{"mode", 1.0f}}}, {"side", {{"mode", 3.0f}}}}, &zipper);
    return s.finish();
}

}  // namespace sonora::native::suites
