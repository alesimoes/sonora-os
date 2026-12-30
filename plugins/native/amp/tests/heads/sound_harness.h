// SPDX-License-Identifier: GPL-3.0-or-later
//
// The checks every head's sound_<head>.cpp runs on its own modes.
#pragma once

#include <cstdint>
#include <vector>

#include "../../src/heads/head_rig.h"

namespace sonora::native::suites::head_sound {

using namespace sonora;
using namespace sonora::native::amp;

struct Mode {
    const char* name;
    std::uint32_t head;  // row of kHeads
    HeadSwitches s;
    bool clean;
    double hum_bar;  // the margin of the solved circuit (origin/main), dB
    bool alias_only = false;
    bool bright = false;  // the Bright switch in
    std::vector<double> eco_gains = {0.5};  // Gain positions the aliasing bar holds Eco at too
};

inline HeadSwitches sw(std::uint32_t channel, bool crunch = false, bool cascade = false, bool boost = false) {
    HeadSwitches s;
    s.channel = channel;
    s.crunch = crunch;
    s.cascade = cascade;
    s.boost = boost;
    return s;
}

// 0 when every mode passes.
int run(const std::vector<Mode>& modes);

}  // namespace sonora::native::suites::head_sound
