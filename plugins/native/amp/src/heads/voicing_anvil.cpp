// SPDX-License-Identifier: GPL-3.0-or-later
//
// Anvil as a cascade (ADR-0417 amendment 3).
// Every figure is our own choice, set against renders through the head's
// cabinet; none is a circuit claim. The printed circuit is in anvil.cpp.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Big and loose: the lowest body, and with the tube rectifier the most give.
HeadSpec anvil_voice(const HeadSwitches& s) {
    const std::uint32_t bank = s.channel == 0 ? 0 : 1;
    CascadeChannel c = bank == 0 ? crunch(60.0, kDriveStack)
                                 : high_gain({1.5e3, 70.0, 170.0, 70.0, 6.5e3, 0.32, 100.0, 9.0, 3600.0}, true,
                                             kDriveStack);
    c.power = s.pentodes ? big_pentodes(0.10) : beam_tetrodes(0.10);
    if (s.tube_rectifier) {
        c.power.sag = 0.24;
        c.power.supply_v -= 40.0;
    }
    c.drive_at_noon = s.pentodes ? 0.85 : 1.0;
    // Loop open: the speaker shapes it, and presence reaches further.
    c.output_ohms = s.modern ? 4.0 : 1.0;
    c.presence_step_db = s.modern ? 1.0 : 0.6;
    c.knobs.gain = knob(channel_knob(HeadKnob::Gain, bank));
    c.knobs.master = knob(channel_knob(HeadKnob::Master, bank));
    c.knobs.presence = knob(channel_knob(HeadKnob::Presence, bank));
    tone_bank(c.knobs, bank);
    return played(c, anvil(s));
}

}  // namespace sonora::native::amp
