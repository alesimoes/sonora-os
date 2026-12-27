// SPDX-License-Identifier: GPL-3.0-or-later
#include "sections.h"

#include <cmath>

namespace sonora::native::console_eq {

dsp::FilterSpec section_spec(const Settings& s, int section, double sample_rate) noexcept {
    dsp::FilterSpec f;
    switch (section) {
    case kHp2: f = {dsp::Shape::HighPass, s.hp_hz, s.hp_q, 0.0}; break;
    case kHp1: f = {dsp::Shape::HighPass1, s.hp_hz, 0.7071067811865476, 0.0}; break;
    case kLow:
        f = {s.low_bell ? dsp::Shape::Peak : dsp::Shape::LowShelf, s.low_hz, s.low_q, s.low_db};
        break;
    case kMid: f = {dsp::Shape::Peak, s.mid_hz, s.mid_q, s.mid_db}; break;
    default:
        f = {s.high_bell ? dsp::Shape::Peak : dsp::Shape::HighShelf, s.high_hz, s.high_q, s.high_db};
        break;
    }
    f.freq_hz = std::fmin(f.freq_hz, 0.45 * sample_rate);
    return f;
}

}  // namespace sonora::native::console_eq
