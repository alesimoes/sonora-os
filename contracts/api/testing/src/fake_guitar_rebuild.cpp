// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/fake_guitar_rebuild.h"

namespace sonora::api::testing {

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

    p.corrective_eq = {{RebuildEqKind::HighPass, 70.0, 0.0, 0.7},
                       {RebuildEqKind::Bell, 320.0, -2.5, 1.2},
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
    p.notes = {"presence 1.1 dB under target: the reference is brighter than the layers reach"};
    return p;
}

}  // namespace sonora::api::testing
