// SPDX-License-Identifier: GPL-3.0-or-later
//
// Chime as a cascade (ADR-0417 amendment 3).
// Every figure is our own choice, set against renders through the head's
// cabinet; none is a circuit claim. The printed circuit is in chime.cpp.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Small pentodes, no loop: chimes clean at low Gain and breaks up early.
HeadSpec chime_voice(const HeadSwitches& s) {
    CascadeChannel c;
    add(c, cascade_stage(1.5e3, 60.0, 14e3, 0.3, 68e3));
    add(c, cascade_stage(1.5e3, 60.0, 12e3, 0.5));
    c.stack = kChimeStack;
    c.stack_after = 1;
    c.gain_at_noon = 0.2;
    c.drive_at_noon = 0.4;
    c.body_db = 2.0;
    c.snub_hz = 9000.0;
    c.power = small_pentodes(0.22);
    c.output_ohms = 4.0;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.master = knob(HeadKnob::Master);
    c.knobs.bass = knob(HeadKnob::Bass);
    c.knobs.treble = knob(HeadKnob::Treble);
    c.knobs.cut = knob(HeadKnob::Cut);
    c.knobs.bright = knob(HeadKnob::Bright);
    return played(c, chime(s));
}

}  // namespace sonora::native::amp
