// SPDX-License-Identifier: GPL-3.0-or-later
//
// 2x12 combo: open back, two speakers. That the back is open is the
// catalogue's row; the first note has it as not confirmed for the original.
//
// The only size found is a retailer's for the current 30 W combo, 702 x 556 x
// 265 mm (second note, [K5]); the vintage cabinet's is unknown.
#include "../cab_model.h"

namespace sonora::native::cab {

BoxModel combo_2x12() {
    BoxModel m{};
    // 18 mm walls assumed, about a quarter of the inside taken by the amp
    // chassis, the rest shared by two. With no back it is not a sealed volume:
    // it is the air behind each cone, not an alignment.
    m.litres_per_speaker = dsp::assumed(32.0);
    m.depth_m = dsp::sourced(0.265);
    m.width_m = dsp::sourced(0.702);
    m.height_m = dsp::sourced(0.556);
    // Far below the 7 or so of a well-sealed box (Small 1973): an open back
    // leaks by design.
    m.leak_q = dsp::assumed(2.0);
    m.slant_degrees = dsp::assumed(0.0);
    m.miked = 0;  // the left one; the two are mirror images
    return m;
}

}  // namespace sonora::native::cab
