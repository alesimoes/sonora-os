// SPDX-License-Identifier: GPL-3.0-or-later
//
// Razor as a cascade (ADR-0417 amendment 3).
// Every figure is our own choice, set against renders through the head's
// cabinet; none is a circuit claim. The printed circuit is in razor.cpp.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Tight and forward: the highest low cuts and the most edge of the four.
HeadSpec razor_voice(const HeadSwitches& s) {
    const bool lead = s.channel >= 1;
    CascadeChannel c = lead ? high_gain({1.5e3, 90.0, 260.0, 90.0, 8e3, 0.5, 140.0, 8.0, 4500.0}, false, kBritishStack)
                            : crunch(90.0, kBritishStack);
    if (!lead && s.crunch) {
        c.stage[2] = cascade_stage(8.2e3, 80.0, 8e3, 0.22, 470e3, false);
        add(c, cascade_stage(1.5e3, 30.0, 8e3, 0.7));
        c.stack_after = 3;
        c.gain_at_noon = 0.16;
        c.snub_hz = 4200.0;
    }
    // The lead pot has its printed capacitor always; the other's is Bright.
    if (lead) c.gain_cap_f = 1e-9;
    c.power = beam_tetrodes(0.10);
    c.drive_at_noon = 1.0;
    c.presence_hz = 3500.0;
    c.knobs.gain = knob(lead ? HeadKnob::Gain2 : HeadKnob::Gain);
    c.knobs.master = knob(lead ? HeadKnob::Master2 : HeadKnob::Master);
    if (!lead) c.knobs.bright = knob(HeadKnob::Bright);
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    c.knobs.depth = knob(HeadKnob::Depth);
    return played(c, razor(s));
}

}  // namespace sonora::native::amp
