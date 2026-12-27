// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel under the common harness checks: latency, non-finite input,
// reset, denormals, zipper, golden, CPU. What each control does is
// test_channel*.cpp.
#include "sonora/measure/measure.h"
#include "sonora/native/channel.h"

namespace sonora::native::suites {

// Every section at work.
measure::Config channel_golden_config() {
    return {{"hpf_freq", 80.0f}, {"lpf_freq", 12000.0f}, {"lf_gain", 4.0f}, {"lmf_gain", -5.0f},
            {"hmf_gain", 3.0f},  {"hf_gain", 4.0f},      {"comp_in", 1.0f}, {"comp_threshold", -30.0f},
            {"gate_in", 1.0f},   {"gate_threshold", -50.0f}};
}

int channel(const measure::Args& args) {
    measure::Suite s("channel", [] { return make_channel(); }, args);
    const measure::Config golden = channel_golden_config();
    measure::check_common(s, golden, {{"default", {}}, {"EQ>DYN", {{"order", 1.0f}}}}, &golden);
    return s.finish();
}

}  // namespace sonora::native::suites
