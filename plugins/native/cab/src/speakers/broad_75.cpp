// SPDX-License-Identifier: GPL-3.0-or-later
//
// Broad 75: a 75 W ceramic 12-inch speaker, scooped, with a high presence.
// The figures stand on the speaker tables of the two notes of 2026-12-27 in
// brain/research; a value without a row there is assumed().
//
// Sourced from the maker's data sheet of the class ([K5] of the first note,
// read 2026-12-27): Fs, and the on-axis curve, sixteen points read by eye off
// the plot of the 8 ohm part (the catalogue's 16 ohm has no plot of its own).
// Reading error about 1 dB and 3 % in frequency. dB is relative to the stated
// 97 dB sensitivity. Above 6 kHz the plot is a comb of narrow modes; one point
// at 10 kHz keeps its mean fall, not its teeth.
//
// The maker states no Thiele-Small figures but Fs, so the rest is ours:
// - radius 0.130 m: the usual piston of a 12-inch cone (the sheet's cut-out
//   is 283 mm across, frame included);
// - Vas 47 L: rho c^2 Sd^2 Cms, with a 30 g moving mass at Fs 85 Hz;
// - Qts 0.7: a light-magnet guitar driver, underdamped on purpose;
// - cone depth 45 mm (the sheet's 94 mm is the whole chassis);
// - break-up 1.3 kHz: where the plot first leaves its smooth piston range,
//   which is a reading of the curve, not a stated figure.
#include "../cab_model.h"

namespace sonora::native::cab {

SpeakerModel broad_75() {
    using dsp::assumed;
    using dsp::doubtful;
    using dsp::sourced;
    constexpr dsp::Origin kSheet = dsp::Origin::Sourced;
    return {
        sourced(85.0),    // fs_hz
        assumed(0.7),     // q_total
        assumed(47.0),    // vas_litres
        assumed(0.130),   // cone_radius_m
        assumed(0.045),   // cone_depth_m
        doubtful(1300.0), // breakup_hz
        {
            {40.0, -12.3, kSheet},
            {60.0, -6.0, kSheet},
            {100.0, -2.0, kSheet},
            {150.0, 0.2, kSheet},
            {260.0, 1.2, kSheet},
            {380.0, -0.3, kSheet},
            {900.0, 2.8, kSheet},
            {1320.0, -1.6, kSheet},
            {1590.0, 3.4, kSheet},
            {2350.0, 10.0, kSheet},
            {2750.0, 5.7, kSheet},
            {3100.0, 8.0, kSheet},
            {4230.0, -1.2, kSheet},
            {4750.0, 0.7, kSheet},
            {6000.0, -15.0, kSheet},
            {10000.0, -24.0, kSheet},
        },
    };
}

}  // namespace sonora::native::cab
