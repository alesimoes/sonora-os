// SPDX-License-Identifier: GPL-3.0-or-later
//
// Forge as a cascade (ADR-0417 amendment 3).
// Every figure is our own choice, set against renders through the head's
// cabinet; none is a circuit claim. The printed circuit is in forge.cpp.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Channel 0 the lead (the plain knobs), channel 1 clean to rhythm with the
// stack straight after the first stage.
HeadSpec forge_voice(const HeadSwitches& s) {
    const bool lead = s.channel == 0;
    CascadeChannel c = lead ? high_gain({1.5e3, 70.0, 220.0, 80.0, 7e3, 0.32, 120.0, 9.0, 3900.0}, s.boost,
                                        kBritishStack)
                            : clean(kBritishStack);
    if (!lead) {
        c.stack_after = 0;
        c.scoop_hz = 650.0;
        c.scoop_db = s.notch ? -9.0 : 0.0;
        c.knobs.bright = knob(HeadKnob::Bright);
    }
    c.power = beam_tetrodes(0.08);
    c.drive_at_noon = 1.0;
    c.knobs.gain = knob(lead ? HeadKnob::Gain : HeadKnob::Gain2);
    c.knobs.master = knob(lead ? HeadKnob::Master : HeadKnob::Master2);
    tone_bank(c.knobs, lead ? 0 : 1);
    c.knobs.presence = knob(HeadKnob::Presence);
    c.knobs.depth = knob(HeadKnob::Depth);
    return played(c, forge(s));
}

}  // namespace sonora::native::amp
