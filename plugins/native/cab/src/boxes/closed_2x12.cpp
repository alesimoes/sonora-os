// SPDX-License-Identifier: GPL-3.0-or-later
//
// 2x12 closed: two speakers side by side, flat baffle. No size was found for
// its original (research note of 2026-12-27): every figure is assumed. The
// front takes the catalogue's proportions (780 x 520); inside, 18 mm ply walls
// leave about 95 litres, about 90 after speakers and bracing.
#include "../cab_model.h"

namespace sonora::native::cab {

BoxModel closed_2x12() {
    using dsp::assumed;
    BoxModel b;
    b.litres_per_speaker = assumed(45.0);
    b.depth_m = assumed(0.30);
    b.width_m = assumed(0.78);
    b.height_m = assumed(0.52);
    // Small's usual figure for the losses of a sealed, unlined box.
    b.leak_q = assumed(7.0);
    b.slant_degrees = assumed(0.0);
    b.miked = 0;  // the left speaker; the two are mirror images
    return b;
}

}  // namespace sonora::native::cab
