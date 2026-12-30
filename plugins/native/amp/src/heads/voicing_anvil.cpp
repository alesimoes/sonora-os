// SPDX-License-Identifier: GPL-3.0-or-later
//
// Anvil as a cascade (ADR-0417 amendment 3).
// The shape is the printed circuit's (anvil.cpp): four stages, the Gain pot
// after the first with its 1 nF across it and the series network ahead of it,
// the stack after the third. The figures are fitted so that level and band
// balance stay near that circuit's renders through the same cabinet, at
// settings from the pots' bottom to near their top; none is a circuit claim.
//
// Both channels are high gain, as printed. An earlier voicing made channel 1
// a low-gain one and left the two networks round the Gain pot out: at a Gain
// near 0, where the capacitor is all that gets through, it was up to 16 LU
// quieter and 10 dB darker than the circuit.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

// Big and loose: the lowest body, and with the tube rectifier the most give.
HeadSpec anvil_voice(const HeadSwitches& s) {
    const std::uint32_t bank = s.channel == 0 ? 0 : 1;
    const bool first = bank == 0;
    CascadeChannel c = high_gain({1.7e3, 13.0, 39.0, 10.0, 20e3, 0.76, 60.0, 1.8, 9000.0}, false, kDriveStack);
    // The printed stack; the channels differ in the treble capacitor.
    c.stack = {250e3, 1e6, 25e3, 47e3, first ? 600e-12 : 680e-12, 20e-9, 20e-9};
    // Divider and roll-off stage by stage: the second is the cold one's drive,
    // the third has the plate capacitor, hence 1 kHz.
    constexpr double kDivider[] = {0.54, 0.040, 0.18, 0.61};
    constexpr double kRollOffHz[] = {3000.0, 2100.0, 1000.0, 2100.0};
    for (std::uint32_t k = 0; k < c.stages; ++k) {
        c.stage[k].divider = kDivider[k];
        c.stage[k].low_pass_hz = kRollOffHz[k];
    }
    c.stage[2].r_cathode = 13e3;
    c.stage[3].high_pass_hz = 5.0;
    // 680k // 2n stays ahead of the pot on the first channel only: more of the
    // bass is held back, from a lower corner.
    c.lift_hz = first ? 80.0 : 1550.0;
    c.lift_floor = first ? 0.088 : 0.128;
    c.gain_cap_f = 1e-9;
    // Standard holds -70 dBc with the Master up, where the pair clips hardest.
    c.oversample = 2;
    c.up_share = 0.2;
    c.scoop_hz = 4000.0;
    c.scoop_db = 3.6;
    c.presence_hz = 1900.0;
    c.presence_step_db = first ? 1.3 : 0.5;
    c.power = s.pentodes ? big_pentodes() : beam_tetrodes();
    if (s.tube_rectifier) c.power.supply_v -= 40.0;
    c.drive_at_noon = 2.52 * (s.pentodes ? 0.85 : 1.0);
    // Loop open: the speaker shapes it.
    c.output_ohms = s.modern ? 4.0 : 1.0;
    c.knobs.gain = knob(channel_knob(HeadKnob::Gain, bank));
    c.knobs.master = knob(channel_knob(HeadKnob::Master, bank));
    c.knobs.presence = knob(channel_knob(HeadKnob::Presence, bank));
    tone_bank(c.knobs, bank);
    const HeadSpec printed = anvil(s);
    // 82k and 90k as printed.
    InverterSpec pi = inverter_pair(422.0);
    pi.r_b = 90e3;
    power_end(c, printed.power, pi, 4.84, kLargeCoreHz);
    return played(c, printed);
}

}  // namespace sonora::native::amp
