// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bell 15: a 15 W alnico 12-inch speaker.
// The figures stand on the speaker tables of the two notes of 2026-12-27 in
// brain/research; a value without a row there is assumed().
//
// Published for this class: 15 W, 15 ohm, alnico, Fs 75 Hz, 75 Hz to 5 kHz,
// 100 dB (maker page). No Thiele-Small set, cone size or break-up is stated.
#include "../cab_model.h"

namespace sonora::native::cab {

namespace {

// Our own shape, not read from the maker's graph (the first note rules that
// out): it holds the stated range within 6 dB of the 400 Hz level and gives
// the upper-mid lift this class is known for. Every point is assumed. dB is
// relative to 400 Hz; the model normalises the level itself.
constexpr CurvePoint ours(double hz, double db) { return {hz, db, dsp::Origin::Assumed}; }

}  // namespace

SpeakerModel bell_15() {
    SpeakerModel m{};
    m.fs_hz = dsp::sourced(75.0);
    // A small alnico magnet on a light cone: less damped than the ceramics.
    m.q_total = dsp::assumed(0.8);
    // rho c^2 Sd^2 Cms at the radius below and a moving mass near 28 g.
    m.vas_litres = dsp::assumed(62.0);
    m.cone_radius_m = dsp::assumed(0.130);  // effective, of a 12-inch frame
    m.cone_depth_m = dsp::assumed(0.060);
    m.breakup_hz = dsp::assumed(1400.0);
    const CurvePoint curve[] = {
        ours(40, -16),  ours(55, -9),   ours(75, -2),    ours(100, 1),    ours(160, 0),
        ours(250, -1),  ours(400, 0),   ours(800, 1),    ours(1200, 0.5), ours(2000, 4),
        ours(2700, 6),  ours(3500, 4),  ours(5000, -3),  ours(6500, -14), ours(9000, -26),
    };
    static_assert(sizeof curve / sizeof curve[0] <= kMaxCurvePoints, "too many points");
    std::uint32_t i = 0;
    for (const CurvePoint& p : curve) m.on_axis[i++] = p;
    return m;
}

}  // namespace sonora::native::cab
