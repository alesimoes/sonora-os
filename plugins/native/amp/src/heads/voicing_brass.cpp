// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brass as a cascade (ADR-0417 amendment 3).
// The shape is the printed circuit's (brass.cpp): with Cascade on, three
// stages, the first Gain pot after the first and the second after the second,
// the stack after the third; off, two pots side by side. The stack is the
// printed one. The other figures are fitted so that level and band balance
// stay near that circuit's renders through the same cabinet; none is a circuit
// claim.
//
// What an earlier voicing got wrong: it took every cathode as fully bypassed,
// while the printed ones carry 0.68 uF, which holds the gain down below some
// 90 Hz (2.7k) and 300 Hz (820 ohm), and it added a 5 dB bell at 150 Hz on
// top. The head was boomy, dull, and with the low heavy, some 5 LU quieter
// than its circuit. The low cuts are now in the coupling corners, one shelf and
// a cut bell, and it has the circuit's much higher gain.
//
// Still short of the circuit. With Gain near 0, Cascade on is some 10 dB
// quieter: the circuit has so much gain that noon is flat against the power
// valves (24 dB less in gives 0.5 dB less out), and gain enough to match the
// bottom of the pot would take the playing-level response under the sound
// test's bar. It is also darker above 6 kHz, and with Cascade off short from
// 1 to 6 kHz on a chord with many partials, where the circuit clips harder.
#include "voicing.h"

namespace sonora::native::amp {

using namespace voicing;

namespace {

// The printed stack (brass.cpp, inverter()).
constexpr dsp::ToneStackCircuit kBrassStack = {250e3, 1e6, 25e3, 33e3, 500e-12, 22e-9, 22e-9};

CascadeChannel cascaded() {
    CascadeChannel c;
    add(c, cascade_stage(1.7e3, 136.0, 21.1e3, 0.125, 68e3));
    add(c, cascade_stage(937.0, 234.0, 12.8e3, 0.134, 470e3));
    add(c, cascade_stage(3.28e3, 69.0, 10.4e3, 0.93, 470e3, false));
    c.gain_after = 0;
    c.gain2_after = 1;
    c.stack_after = 2;
    c.gain_at_noon = 1.48;
    c.drive_at_noon = 0.573;
    c.lift_hz = 198.0;
    c.lift_floor = 0.86;
    c.body_hz = 278.0;
    c.body_db = -3.1;
    c.scoop_hz = 5100.0;
    c.scoop_db = 1.8;
    c.snub_hz = 6650.0;
    c.presence_hz = 7000.0;
    c.output_ohms = 2.12;
    c.power = big_pentodes(0.072);
    return c;
}

// Cascade off: two channels side by side, the first bright ("jumpered").
CascadeChannel jumpered() {
    CascadeChannel c;
    add(c, cascade_stage(1.08e3, 200.0, 3.03e3, 0.265, 68e3));
    add(c, cascade_stage(600.0, 66.0, 12.6e3, 0.0512, 470e3));
    c.jumpered = true;
    c.stack_after = 1;
    c.gain_at_noon = 0.542;
    c.drive_at_noon = 0.345;
    c.lift_hz = 134.0;
    c.lift_floor = 0.80;
    c.body_hz = 113.0;
    c.body_db = -5.1;
    c.scoop_hz = 300.0;
    c.scoop_db = -4.5;
    c.snub_hz = 12.1e3;
    c.presence_hz = 4600.0;
    c.output_ohms = 1.27;
    c.power = big_pentodes(0.189);
    return c;
}

}  // namespace

// No master: its Gain drives the power valves.
HeadSpec brass_voice(const HeadSwitches& s) {
    CascadeChannel c = s.cascade ? cascaded() : jumpered();
    c.stack = kBrassStack;
    c.knobs.gain = knob(HeadKnob::Gain);
    c.knobs.gain2 = knob(HeadKnob::Gain2);
    tone_bank(c.knobs, 0);
    c.knobs.presence = knob(HeadKnob::Presence);
    return played(c, brass(s));
}

}  // namespace sonora::native::amp
