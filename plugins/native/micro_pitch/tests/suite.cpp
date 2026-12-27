// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Micro Pitch against the common bars; its own behaviour is in
// test_micro_pitch.cpp.
#include "sonora/measure/measure.h"
#include "sonora/native/micro_pitch.h"

namespace sonora::native::suites {

// The golden configuration, shared with the host tests (sonora-dsp-measure
// --host-fixture).
measure::Config micro_pitch_golden_config() {
    return {{"detune_a", 11.0f}, {"detune_b", 7.0f}, {"delay_a", 17.0f}, {"delay_b", 24.0f},
            {"width", 80.0f}, {"mono_safety", 60.0f}, {"mix", 50.0f}};
}

int micro_pitch(const measure::Args& args) {
    measure::Suite s("micro_pitch", [] { return make_micro_pitch(); }, args);
    const measure::Config golden = micro_pitch_golden_config();
    measure::check_common(s, golden, {{"dry path, mix 0", {{"mix", 0.0f}}}, {"doubler, mix 0", {{"mode", 1.0f}, {"mix", 0.0f}}}});
    const measure::Config doubler = {{"mode", 1.0f}, {"detune_a", 20.0f}, {"mix", 50.0f}};
    measure::check_zipper(s, doubler, ", doubler");
    measure::check_nonfinite(s, doubler);
    // The most splices a second, both voices.
    measure::check_cpu(s, {{"detune_a", 50.0f}, {"detune_b", 50.0f}}, ", 50 ct");
    return s.finish();
}

}  // namespace sonora::native::suites
