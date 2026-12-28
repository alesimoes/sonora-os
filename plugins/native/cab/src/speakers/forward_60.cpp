// SPDX-License-Identifier: GPL-3.0-or-later
//
// Forward 60: a 60 W ceramic 12-inch speaker, loud in the upper mids.
// The figures stand on the speaker tables of the two notes of 2026-12-27 in
// brain/research; a value without a row there is assumed().
#include "../cab_model.h"

namespace sonora::native::cab {

SpeakerModel forward_60() {
    // The maker states Fs 75 Hz, 70 Hz - 5 kHz and 100 dB. It states no Q_ts,
    // Vas, cone geometry or break-up in our notes: those are typical 12-inch
    // figures, our choice. The level does not enter, the response is
    // normalised.
    return {
        dsp::sourced(75.0),  // fs_hz
        dsp::assumed(0.6),   // q_total
        dsp::assumed(50.0),  // vas_litres
        dsp::assumed(0.13),  // cone_radius_m: effective, not the 12-inch frame
        dsp::assumed(0.04),  // cone_depth_m: between the two depths assumed for the others
        dsp::assumed(1200.0),  // breakup_hz
        // Not read off the maker's graph, so every point is Assumed: our own
        // shape, falling to about -10 dB just outside the stated range, with
        // the upper-mid rise this class is known for. dB re 400 Hz.
        {{50, -18}, {70, -9}, {90, -3}, {120, -1.5}, {200, -1}, {400, 0}, {800, 0}, {1200, 1},
         {2000, 5}, {2600, 6}, {3300, 4}, {4000, 5}, {5000, -2}, {6000, -12}, {8000, -22}, {12000, -32}},
    };
}

}  // namespace sonora::native::cab
