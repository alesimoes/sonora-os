// SPDX-License-Identifier: GPL-3.0-or-later
//
// 4x12 straight: closed, flat front, 770 x 755 x 365 mm outside (maker's page
// of the straight vintage 4x12,
// https://www.marshall.com/us/en/product/1960ax-4x12-angled-cabinet?pid=1007278,
// research note of 2026-12-27, circuit values, [K3]).
#include "../cab_model.h"

namespace sonora::native::cab {

BoxModel straight_4x12() {
    BoxModel b;
    // Inside, with 18 mm panels and the baffle set back behind the grille:
    // about 734 x 719 x 300 mm, 158 litres, a quarter each, less the driver.
    b.litres_per_speaker = dsp::assumed(37.0);
    b.width_m = dsp::sourced(0.770);
    b.height_m = dsp::sourced(0.755);
    b.depth_m = dsp::sourced(0.365);
    // Small's usual figure for the losses of a sealed box (Small 1972).
    b.leak_q = dsp::assumed(7.0);
    b.slant_degrees = dsp::sourced(0.0);
    b.miked = 0;  // top left; the four places mirror each other on a flat front
    return b;
}

}  // namespace sonora::native::cab
