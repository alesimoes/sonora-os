// SPDX-License-Identifier: GPL-3.0-or-later
//
// Warm 25: a 25 W ceramic 12-inch speaker with a light cone and early break-up.
// Its class is the 25 W G12M (research note of 2026-12-27, [K7]).
//
// Fs: maker's page, https://celestion.com/product/g12m-greenback/.
// on_axis: sixteen points read by eye on 2026-12-27 from the 8 ohm sound
// pressure graph of that page (T1221), in dB as printed. Reading error about
// 1 dB and 5 % in frequency; above 5 kHz, where the line is steep and jagged,
// 3 dB (marked doubtful). The picture is not stored.
// The maker states no Qts, Vas, cone size or break-up frequency: assumed.
#include "../cab_model.h"

namespace sonora::native::cab {

SpeakerModel warm_25() {
    using dsp::Origin;
    constexpr Origin S = Origin::Sourced, D = Origin::Doubtful;
    SpeakerModel m;
    m.fs_hz = dsp::sourced(75.0);
    // Typical of a 12-inch guitar driver with a 35 oz ceramic magnet. In the
    // box of straight_4x12 they put the system resonance near 128 Hz with a
    // Q near 1.2 (Small 1972).
    m.q_total = dsp::assumed(0.70);
    m.vas_litres = dsp::assumed(70.0);
    // Effective radius and depth of a cone in a 283 mm cut-out.
    m.cone_radius_m = dsp::assumed(0.130);
    m.cone_depth_m = dsp::assumed(0.035);
    // Where the published curve leaves its smooth part and climbs.
    m.breakup_hz = dsp::assumed(1500.0);
    const CurvePoint curve[] = {
        {20, 68, S},    {30, 78, S},     {60, 90, S},    {100, 95.5, S},  {200, 97.5, S},  {380, 96, S},
        {900, 100, S},  {1500, 95.5, S}, {2400, 105.5, S}, {2800, 100.5, S}, {3300, 107, S}, {4000, 104, S},
        {5000, 98.5, S}, {7000, 78, D},  {10000, 80, D}, {16000, 70, D},
    };
    static_assert(sizeof curve / sizeof curve[0] <= kMaxCurvePoints, "too many points");
    std::uint32_t n = 0;
    for (const CurvePoint& p : curve) m.on_axis[n++] = p;
    return m;
}

}  // namespace sonora::native::cab
