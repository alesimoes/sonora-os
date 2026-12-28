// SPDX-License-Identifier: GPL-3.0-or-later
//
// The five sections of AS Console EQ as filter specs, from one set of
// settings. process() and the response model both build them here, so what is
// drawn is what runs.
#pragma once

#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::console_eq {

// The high pass is a second-order section and a first-order one: 18 dB/oct.
enum Section : int { kHp2 = 0, kHp1, kLow, kMid, kHigh, kSectionCount };

struct Settings {
    double hp_hz = 80.0, hp_q = 1.0;
    double low_hz = 60.0, low_q = 0.71, low_db = 0.0;
    bool low_bell = false;
    double mid_hz = 1600.0, mid_q = 0.9, mid_db = 0.0;
    double high_hz = 12000.0, high_q = 0.71, high_db = 0.0;
    bool high_bell = false;
};

// A corner the rate cannot hold is moved just under it.
dsp::FilterSpec section_spec(const Settings& s, int section, double sample_rate) noexcept SONORA_RT;

}  // namespace sonora::native::console_eq
