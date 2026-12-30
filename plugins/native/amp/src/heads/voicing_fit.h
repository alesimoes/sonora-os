// SPDX-License-Identifier: GPL-3.0-or-later
//
// The figures of a cascade voicing that are fitted, not printed: they keep
// level and band balance near the printed circuit's renders through the same
// cabinet, rendered at 768 kHz and decimated so that nothing aliased is fitted
// to. None of them is a circuit claim. Printed parts are set in each head's
// own file. Not real-time.
#pragma once

#include "cascade.h"

namespace sonora::native::amp::voicing {

struct Fitted {
    // Per stage: the coupling network's corner, the plate's roll-off and what
    // is left of the plate's swing at the next grid.
    double coupling_hz[kMaxCascadeStages];
    double roll_off_hz[kMaxCascadeStages];
    double divider[kMaxCascadeStages];
    double gain_at_noon, drive_at_noon;
    double lift_hz, lift_floor;  // floor 1: none
    double body_hz, body_db;
    double scoop_hz, scoop_db;
    double snub_hz, presence_hz, depth_hz, output_ohms, sag;
};

// The stages must be there already (cathodes, plate loads, grid resistors).
inline void apply(CascadeChannel& c, const Fitted& f) {
    for (std::uint32_t k = 0; k < c.stages; ++k) {
        c.stage[k].high_pass_hz = f.coupling_hz[k];
        c.stage[k].low_pass_hz = f.roll_off_hz[k];
        c.stage[k].divider = f.divider[k];
    }
    c.gain_at_noon = f.gain_at_noon;
    c.drive_at_noon = f.drive_at_noon;
    c.lift_hz = f.lift_hz;
    c.lift_floor = f.lift_floor;
    c.body_hz = f.body_hz;
    c.body_db = f.body_db;
    c.scoop_hz = f.scoop_hz;
    c.scoop_db = f.scoop_db;
    c.snub_hz = f.snub_hz;
    c.presence_hz = f.presence_hz;
    c.depth_hz = f.depth_hz;
    c.output_ohms = f.output_ohms;
    c.power.sag = f.sag;
}

}  // namespace sonora::native::amp::voicing
