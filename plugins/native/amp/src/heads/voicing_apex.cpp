// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apex as a cascade (ADR-0417 amendment 3).
// Every figure is our own choice, set against renders through the head's
// cabinet; none is a circuit claim. The printed circuit is in apex.cpp.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Clean, crunch and lead, one bank each; mid-forward and stiff.
HeadSpec apex_voice(const HeadSwitches& s) {
    const std::uint32_t channel = std::min<std::uint32_t>(s.channel, 2);
    CascadeChannel c = channel == 0   ? clean(kCleanStack)
                       : channel == 1 ? crunch(80.0, kBritishStack)
                                      : high_gain({1.5e3, 70.0, 200.0, 80.0, 7.5e3, 0.19, 150.0, 8.0, 4200.0}, false,
                                                  kBritishStack);
    if (channel == 1) c.gain_at_noon = 0.22;
    // The stiffest clean: nothing lifted, and its couplings keep hum out.
    if (channel == 0) {
        c.stage[0].high_pass_hz = c.stage[1].high_pass_hz = 90.0;
        c.gain_at_noon = 0.07;
        c.body_db = 0.0;
    }
    // Only the lead's printed Gain pot has the capacitor across it.
    if (channel == 2) c.gain_cap_f = 1e-9;
    c.power = big_pentodes(0.06);
    c.drive_at_noon = 0.8;
    c.knobs.gain = knob(channel_knob(HeadKnob::Gain, channel));
    c.knobs.master = knob(channel_knob(HeadKnob::Master, channel));
    c.knobs.presence = knob(channel_knob(HeadKnob::Presence, channel));
    tone_bank(c.knobs, channel);
    c.knobs.depth = knob(HeadKnob::Depth);
    return played(c, apex(s));
}

}  // namespace sonora::native::amp
