// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tight 20: a 20 W ceramic 12-inch speaker.
// Its class is the 20 W G12 EVH (research note of 2026-12-27, circuit values,
// "Speakers and cabinets (additions)").
//
// Fs: maker's page, https://celestion.com/product/g12-evh/.
// on_axis: sixteen points read by eye on 2026-12-27 from the 8 ohm sound
// pressure graph of that page (T5658), in dB as printed. Reading error about
// 1 dB and 5 % in frequency; above 5 kHz, where the line is steep and jagged,
// 3 dB (marked doubtful). The picture is not stored.
// The maker states no Qts, Vas, cone size or break-up frequency: assumed, and
// the same as warm_25's, which shares its frame, magnet, coil and Fs. What
// tells the two apart here is the published curve.
#include "../cab_model.h"

namespace sonora::native::cab {

SpeakerModel tight_20() {
    using dsp::Origin;
    constexpr Origin S = Origin::Sourced, D = Origin::Doubtful;
    SpeakerModel m;
    m.fs_hz = dsp::sourced(75.0);
    m.q_total = dsp::assumed(0.70);
    m.vas_litres = dsp::assumed(70.0);
    m.cone_radius_m = dsp::assumed(0.130);
    m.cone_depth_m = dsp::assumed(0.035);
    m.breakup_hz = dsp::assumed(1500.0);
    const CurvePoint curve[] = {
        {20, 79, S},    {30, 82, S},     {60, 93.5, S},  {100, 96, S},    {200, 96, S},   {380, 95, S},
        {800, 98.5, S}, {1500, 91, S},   {2450, 104, S}, {2900, 99.5, S}, {3400, 105.5, S}, {4100, 101.5, S},
        {5000, 97, S},  {6300, 88.5, D}, {8000, 71, D},  {13000, 79, D},
    };
    static_assert(sizeof curve / sizeof curve[0] <= kMaxCurvePoints, "too many points");
    std::uint32_t n = 0;
    for (const CurvePoint& p : curve) m.on_axis[n++] = p;
    return m;
}

}  // namespace sonora::native::cab
