// SPDX-License-Identifier: GPL-3.0-or-later
//
// 4x12 slant: closed, the upper pair leaning back.
//
// The outside size, 770 x 755 x 365 mm, is the maker's and retailers' figure
// for the angled cabinet of the class ([K1], [K2] of the first note of
// 2026-12-27). The rest is not published and is ours:
// - slant 10 degrees;
// - 35.5 L a speaker: 18 mm panels and a 30 mm recess for the grille leave
//   about 158 L; the lean takes about 8 L and four speakers about 8 L more;
// - leakage Q 7, the usual figure for a closed box (Small 1972).
// With Broad 75 this is a closed-box resonance near 130 Hz at Qtc 1.1.
#include "../cab_model.h"

namespace sonora::native::cab {

BoxModel slant_4x12() {
    using dsp::assumed;
    using dsp::sourced;
    return {
        assumed(35.5),   // litres_per_speaker
        sourced(0.365),  // depth_m
        sourced(0.770),  // width_m
        sourced(0.755),  // height_m
        assumed(7.0),    // leak_q
        assumed(10.0),   // slant_degrees
        0,               // miked: upper left, one of the leaning pair
    };
}

}  // namespace sonora::native::cab
