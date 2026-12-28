// SPDX-License-Identifier: GPL-3.0-or-later
//
// 4x12 oversize: closed, wider and with more air behind each speaker.
//
// Outside size 835 x 765 x 362 mm: the retailers' figure for the reference
// cabinet of this class (brain/research/2026-12-27-classic-guitar-heads-and-
// cabinets.md, section 3). The model takes these outside figures as the
// baffle and the path round it; the air inside is derived below.
#include "../cab_model.h"

namespace sonora::native::cab {

BoxModel oversize_4x12() {
    // 43 litres a speaker: inside 799 x 729 x 326 mm with 18 mm walls (assumed)
    // is 190 litres, less about a tenth for speakers and bracing, over four.
    // With forward_60 the closed-box alignment (Small 1972) is then near
    // 110 Hz with a Q near 0.9.
    return {
        dsp::assumed(43.0),   // litres_per_speaker
        dsp::sourced(0.362),  // depth_m
        dsp::sourced(0.835),  // width_m
        dsp::sourced(0.765),  // height_m
        dsp::assumed(7.0),    // leak_q: Small's usual figure for a sealed, lossy box
        dsp::assumed(0.0),    // slant_degrees: a straight front
        0,                    // miked: top left
    };
}

}  // namespace sonora::native::cab
