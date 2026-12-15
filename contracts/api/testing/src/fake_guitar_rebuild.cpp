// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/fake_guitar_rebuild.h"

#include <cmath>

namespace sonora::api::testing {

namespace {

// A smooth tilt with one resonance, on the 1/96-octave grid: enough shape
// for the window and the tolerance check, cheap to build.
RebuildCurve fake_curve(double tilt_db_per_oct, double bump_hz, double bump_db) {
    RebuildCurve c;
    c.points_per_octave = kMinRebuildCurvePointsPerOctave;
    const std::size_t n = rebuild_curve_points(c.points_per_octave);
    c.db.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double oct = std::log2(rebuild_curve_hz(c.points_per_octave, i) / 1000.0);
        const double from_bump = std::log2(rebuild_curve_hz(c.points_per_octave, i) / bump_hz);
        c.db[i] = tilt_db_per_oct * oct + bump_db * std::exp(-from_bump * from_bump * 200.0);
    }
    return c;
}

}  // namespace

RebuildProposal fake_rebuild_proposal() {
    RebuildProposal p;
    // A dull, muddy guitar against a brighter reference: body and low-mid
    // high, presence and bite low. Region order: low body low_mid presence bite fizz.
    p.current.band_db = {-8.0, -4.0, -5.0, -12.0, -16.0, -24.0};
    p.current.side_db = {-12.0, -3.0, -2.0, -2.0, -3.0, -6.0};
    p.current.mud_index_db = 4.5;
    p.current.harsh_index_db = 2.0;
    p.current.crest_db = 9.0;
    p.target = p.current;
    p.target.band_db = {-8.0, -5.5, -7.0, -9.5, -13.0, -24.0};
    p.target.mud_index_db = 2.0;
    p.target.crest_db = 10.5;
    p.current.curve = fake_curve(-3.0, 330.0, 3.0);
    p.target.curve = fake_curve(-1.5, 3300.0, 0.0);

    p.corrective_eq = {{RebuildEqKind::HighPass, 70.0, 0.0, 0.7},
                       {RebuildEqKind::Bell, 320.0, -2.5, 1.2},
                       {RebuildEqKind::Bell, 3310.0, -1.0, 18.0},
                       {RebuildEqKind::HighShelf, 7500.0, -1.5, 0.7}};

    RebuildLayer body;
    body.name = "Gtr Body";
    body.low_hz = 110.0;
    body.high_hz = 950.0;
    body.drive_db = 6.0;
    body.send_db = -14.0;
    RebuildLayer presence;
    presence.name = "Gtr Presence";
    presence.low_hz = 1600.0;
    presence.high_hz = 5200.0;
    presence.notch = true;
    presence.notch_hz = 3300.0;
    presence.notch_db = -3.0;
    presence.notch_q = 2.0;
    presence.drive_db = 9.0;
    presence.send_db = -10.0;
    presence.width_pct = 120.0;
    p.layers = {body, presence};

    p.predicted.measure = p.target;
    p.predicted.measure.band_db[3] = -10.6;   // presence 1.1 dB short
    p.predicted.loudness_delta_lu = 0.3;
    p.predicted.low_mono_correlation = 0.93;
    // Within 1 dB of the target everywhere, and under it in the fizz band.
    p.predicted.measure.curve = p.target.curve;
    for (std::size_t i = 0; i < p.predicted.measure.curve.db.size(); ++i)
        p.predicted.measure.curve.db[i] -= 0.5 + 0.4 * std::sin(0.37 * static_cast<double>(i));
    p.match_gain = fake_curve(1.5, 330.0, -3.0);
    p.render.track_name = "Gtr Match";
    p.render.audio_file = "Audio Files/Gtr Match_01.wav";
    p.render.gains_file = "Audio Files/Gtr Match_01.spectral.f32";
    p.render.sidecar = "Audio Files/Gtr Match_01.spectral.json";
    p.render.fft_size = 131072;
    p.render.phase = SpectralPhase::Minimum;
    p.predicted.iterations = 37;
    p.predicted.stop = RebuildStop::WithinTolerance;
    p.notes = {"presence 1.1 dB under target: the reference is brighter than the layers reach"};
    return p;
}

}  // namespace sonora::api::testing
