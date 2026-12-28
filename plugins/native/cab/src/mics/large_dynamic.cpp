// SPDX-License-Identifier: GPL-3.0-or-later
//
// Large dynamic: a moving-coil cardioid with a large diaphragm and full lows.
//
// on_axis: read from the response plot of the maker's product specification
// (V1.1, page 2) for the microphone the research note's large dynamic row
// stands for, with its bass switch at the full-range ("music") setting, in dB
// against 1 kHz. Reading error about 0.5 dB, about 1.5 dB above 15 kHz where
// the curve is steep. The plot starts at 40 Hz, so nothing below is claimed.
// The other bass settings are not modelled.
//
// curve_metres: the sheet states a free-field figure and no distance; 1 m is
// the usual measuring distance, assumed.
//
// gradient: the sheet names a cardioid. Its polar plot moves with frequency
// (at 90 degrees about -3.5 dB at 125 Hz, -7.5 dB at 1 kHz, -16 dB at
// 16 kHz); the contract holds one figure, so the narrowing is not modelled.
//
// Position and distance are cab_model.cpp's geometry; this file gives it the
// curve, its distance and the pattern that sets the proximity effect.
#include "../cab_model.h"

namespace sonora::native::cab {

MicModel large_dynamic_mic() {
    using dsp::Origin;
    constexpr Origin kRead = Origin::Sourced;
    return {dsp::sourced(0.5),
            dsp::assumed(1.0),
            {{40.0, -7.8, kRead},
             {50.0, -5.4, kRead},
             {63.0, -2.5, kRead},
             {80.0, -0.5, kRead},
             {100.0, 0.0, kRead},
             {1000.0, 0.0, kRead},
             {2000.0, 2.2, kRead},
             {3000.0, 4.9, kRead},
             {4000.0, 7.3, kRead},
             {4700.0, 7.9, kRead},
             {6000.0, 7.2, kRead},
             {8000.0, 5.1, kRead},
             {12500.0, 5.3, kRead},
             {14500.0, 4.3, Origin::Doubtful},
             {17000.0, -1.8, Origin::Doubtful},
             {20000.0, -10.5, Origin::Doubtful}}};
}

}  // namespace sonora::native::cab
