// SPDX-License-Identifier: GPL-3.0-or-later
//
// Condenser: a large dual-diaphragm studio condenser switched to cardioid, the
// widest range of the four (stated 20 Hz - 20 kHz).
//
// Curve: sixteen points read by eye from the cardioid plot, low-cut switch off,
// of the maker's operating manual for this class of microphone (2 dB grid;
// reading +/-0.3 dB; the manual's own tolerance is +/-2 dB). The research note
// names the sheet. The plot is "measured in free-field conditions
// (IEC 60268-4)" with no distance printed: 1 m, the usual one, is our
// assumption. The manual also says the built-in bass compensation makes the
// cardioid response uniform at 30 to 40 cm; the model agrees within 3 dB from
// 50 Hz up.
//
// Polar pattern: one gradient share, the ideal cardioid. The manual also has
// omni (gradient 0: rise of 4 dB near 9 kHz, -7 dB at 20 kHz) and figure of
// eight (gradient 1: 2 dB near 5.5 kHz, -12.5 dB at 20 kHz). AS Cab has no
// pattern choice (cab_model.h), so only cardioid is modelled.
//
// Proximity: not plotted. It is computed from the gradient share and the
// distance (cab_model.h, step 5), so it rests on the ideal cardioid.
#include "../cab_model.h"

namespace sonora::native::cab {

MicModel condenser_mic() {
    constexpr auto kRead = dsp::Origin::Sourced;
    return {dsp::sourced(0.5),
            dsp::assumed(1.0),
            {{20, -7.9, kRead},
             {30, -5.2, kRead},
             {40, -3.0, kRead},
             {50, -1.5, kRead},
             {75, 0.0, kRead},
             {1000, 0.0, kRead},
             {5000, 0.0, kRead},
             {6000, 0.6, kRead},
             {7000, 1.6, kRead},
             {8000, 2.2, kRead},
             {9000, 2.4, kRead},
             {10000, 2.1, kRead},
             {11500, 1.4, kRead},
             {13000, 0.3, kRead},
             {16000, -3.6, kRead},
             {20000, -9.6, kRead}}};
}

}  // namespace sonora::native::cab
