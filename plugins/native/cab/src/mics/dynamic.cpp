// SPDX-License-Identifier: GPL-3.0-or-later
//
// Dynamic: a small moving-coil cardioid with a presence rise.
//
// Source: the maker's data sheet for the reference of this class, the small
// dynamic row (N1) of brain/research/2026-12-27-classic-guitar-heads-and-
// cabinets.md, section 4.
//
// Curve: sixteen points read by eye from its on-axis graph. Reading error
// about 0.7 dB and 5 % in frequency, more on the steep top octave. Between
// them: the rise from 40 to 200 Hz, a shallow dip near 400 Hz, the presence
// peak near 6 kHz, three ripples of the grille and capsule, the fall-off.
//
// Pattern: the sheet states cardioid, so the gradient share is 0.5. Its polar
// plots are wider at 125 Hz (the rear only about 11 dB down) and have rear
// lobes at the top; one gradient cannot carry that, and the model has no
// angle of incidence, so it is not modelled.
//
// Distance of the curve: the sheet prints none. 0.6 m is our assumption, and
// the proximity effect of every nearer placement is relative to it.
#include "../cab_model.h"

namespace sonora::native::cab {

MicModel dynamic_mic() {
    constexpr dsp::Origin read = dsp::Origin::Sourced;
    return {dsp::sourced(0.5),
            dsp::assumed(0.6),
            {{40.0, -11.5, read},
             {100.0, -4.5, read},
             {200.0, -0.5, read},
             {400.0, -1.4, read},
             {1000.0, 0.1, read},
             {2000.0, 0.6, read},
             {3200.0, 2.3, read},
             {5000.0, 5.2, read},
             {6200.0, 6.3, read},
             {7200.0, 3.2, read},
             {8100.0, 2.1, read},
             {9300.0, 4.1, read},
             {11100.0, 1.2, read},
             {12100.0, 2.1, read},
             {15000.0, -4.7, read},
             {16300.0, -8.2, read}}};
}

}  // namespace sonora::native::cab
