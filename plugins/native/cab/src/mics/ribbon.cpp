// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ribbon: a figure of eight, the class of the "ribbon, figure 8" row of
// brain/research/2026-12-27-classic-guitar-heads-and-cabinets.md section 4.
// The figures are that maker's data sheet and manual. This file is data only:
// cab_model.h turns the pattern, the place and the distance into a response.
//
// Curve: the printed line's turns as sixteen points (the most a curve holds), read by
// eye. The sheet's frequency grid is not a true logarithmic one, so each
// frequency is placed between its two nearest axis labels and may be a third
// of an octave out; levels are within 0.7 dB. Hence Doubtful. The sheet states
// 30 Hz to 15 kHz within 3 dB, which the reading keeps.
//
// Pattern: figure of eight, so all of it is gradient: cos(angle) off axis,
// the rear lobe equal and inverted, and the most proximity effect there is.
// The sheet's polar plot narrows a little at 10 kHz; MicModel has no term for
// it, and no control turns the microphone.
//
// Distance of the curve: the sheet states none. The manual says a ribbon of
// this kind is flat at about six feet; that is a general statement and not a
// measurement condition, hence Assumed. A shorter figure would take proximity
// bass away at every distance (about 1 dB at 100 Hz for 1 m).
#include "../cab_model.h"

namespace sonora::native::cab {

MicModel ribbon_mic() {
    constexpr auto kRead = dsp::Origin::Doubtful;
    return {dsp::sourced(1.0),
            dsp::assumed(1.83),
            {{21.0, -4.7, kRead},
             {29.0, -1.2, kRead},
             {36.0, 1.4, kRead},
             {57.0, 0.5, kRead},
             {85.0, -1.3, kRead},
             {300.0, -1.8, kRead},
             {600.0, -2.4, kRead},
             {920.0, -1.1, kRead},
             {1400.0, -0.1, kRead},
             {2100.0, 1.4, kRead},
             {2650.0, 0.8, kRead},
             {3800.0, 1.5, kRead},
             {10000.0, -0.4, kRead},
             {12500.0, -1.8, kRead},
             {16500.0, -2.9, kRead},
             {18300.0, -0.7, kRead}}};
}

}  // namespace sonora::native::cab
