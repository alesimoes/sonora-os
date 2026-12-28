// SPDX-License-Identifier: GPL-3.0-or-later
//
// Solid 100: a 100 W ceramic 12-inch speaker with a heavy magnet.
// The figures stand on the speaker tables of the two notes of 2026-12-27 in
// brain/research (8 ohm, 99 dB, 50 oz, Fs 85 Hz, 80 Hz - 5.5 kHz, maker page);
// a value without a row there is assumed(). The maker states no Thiele-Small
// figure but Fs.
//
// The curve was not read from the maker's graph: every point is our own shape,
// held to the stated range and to the maker's description (strong lows, firm
// middle, restrained top).
#include "../cab_model.h"

namespace sonora::native::cab {

SpeakerModel solid_100() {
    using dsp::assumed;
    using dsp::sourced;
    SpeakerModel m;
    m.fs_hz = sourced(85.0);
    // The heavy magnet damps the resonance: low in the guitar 12-inch class.
    m.q_total = assumed(0.55);
    m.vas_litres = assumed(55.0);
    // The piston of a nominal 12-inch cone (Sd near 530 cm2).
    m.cone_radius_m = assumed(0.13);
    m.cone_depth_m = assumed(0.045);
    // A stiff high-power cone holds together a little higher than a light one.
    m.breakup_hz = assumed(1300.0);

    // dB against 800 Hz.
    constexpr CurvePoint shape[] = {
        {50, -15},  {85, -4},   {120, -2},   {200, -1.5}, {400, -1},  {800, 0},    {1200, 0},    {1800, 2},
        {2400, 4},  {3200, 3},  {4200, 3},   {5500, -3},  {7000, -13}, {9000, -23}, {12000, -32},
    };
    static_assert(sizeof shape / sizeof shape[0] <= kMaxCurvePoints, "too many points");
    std::uint32_t i = 0;
    for (const CurvePoint& p : shape) m.on_axis[i++] = p;
    return m;
}

}  // namespace sonora::native::cab
