// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tube drive (ADR-0011 §6, N2): one common-cathode high-mu triode stage,
// solved from the circuit at an oversampled rate (common/dsp triode.h).
//
//   input -> drive -> oversample (2x/4x/8x) -> triode stage -> decimate
//         -> normalise and re-invert -> auto level, output -> mix with
//            the dry signal, delayed to match
//
// What the parameters mean, measured by tests/suite.cpp:
// - Drive: the volts at the stage's input per unit of full scale, in dB:
//   at 0 dB a full-scale sine is 1 V peak at vin. The harmonic profile at
//   each drive and frequency is the circuit's, held to an ngspice
//   simulation of the same netlist (tests/spice/).
// - Auto level: divides the output by the drive, so a clean signal comes
//   out at the level it went in whatever the drive; heavier drive then
//   reads as more distortion, not as more level. Off, the drive is also
//   an input gain.
// - Output, mix: after the stage. The dry signal is delayed by the
//   oversampler's latency, so mixing never combs.
// - Quality: the oversampling factor. Reconfigures and changes latency
//   (ADR-0011 §1.5), so it is not automatable. A new instance opens at
//   standard (4x), ADR-0011 Amendment 5; "off" (index 3, appended so saved
//   indices never move) runs at the session rate: no latency, more aliasing
//   than eco.
//
// The stage inverts, as every common-cathode stage does; the processor
// inverts back, so a mix of dry and processed never cancels.
//
// Its output is normalised by the stage's small-signal gain at 1 kHz, so
// unity drive with auto level on is unity gain for a quiet signal.
//
// - Noise, hum (slice 5): the stage's own thermal and shot noise and the
//   supply's ripple at its output, each from the circuit (common/dsp
//   triode.h, small_signal_noise; supply.h), at the modelled level at
//   100 % and digitally silent at 0 %, the default until the owner rules
//   on ADR-0011 "For the owner" item 7. The noise is added after the drive
//   gain, at the stage's input, so the drive does not scale it but the
//   stage's response and auto level act on it as on the signal; the hum enters at the load. Both are in the processed
//   path, so mix scales them. Mains (50 or 60 Hz) sets the ripple's
//   frequencies; it reconfigures (the supply is integrated in prepare()).
//
// - Transformer, sag (slice 3): the output stage after the triode: a
//   push-pull driver on a sagging supply into an output transformer with a
//   Jiles-Atherton core (common/dsp transformer.h). It sees the signal at
//   the level auto level leaves it at (1.0 = 250 V at the driver), so the
//   core saturates on bass first, with the hysteresis loop widest there,
//   and the driver's rail falls with the current it draws (the sag a
//   one-stage preamp is too light a load to show). Transformer is the
//   share of the processed path that goes through the stage; 0 % bypasses
//   it exactly (the default: the sound of slice 5, to the bit). Sag is the
//   supply's source resistance, 0 % a stiff rail. The stage has no latency.
//
// - The editor's graph (ADR-0272): the transfer curve and harmonics 2 to 8 of
//   a -12 dBFS, 1 kHz sine, from the stage's mid-band static solution
//   (tube_response.cpp). It leaves out grid current and its bias shift: up
//   to 1 V at the stage it matches the processor within 0.2 dB (transfer)
//   and 0.6 dB (harmonics); at 2 V the processor compresses 2.3 dB more.
//
// Not yet (ADR-0011 N2, planning/BACKLOG.md): the bias as a parameter,
// flicker noise and heater hum (slice 5 follow-ups), a transformer
// checked against a SPICE core model.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_tube();

// The analytic response the editor draws: the static transfer curve and the
// harmonics 2 to 8, from the triode stage's device law and circuit
// (response.h, ADR-0272).
const ResponseModel* tube_response() noexcept;

namespace tube {
enum : std::uint32_t {
    kBypass = 0,
    kDrive,
    kOutput,
    kMix,
    kAutoLevel,
    kQuality,
    kNoise,
    kHum,
    kMains,
    kTransformer,
    kSag,
    kParamCount,
};
// Oversampling factor of each quality choice.
constexpr std::uint32_t kFactors[] = {2, 4, 8, 1};
}  // namespace tube

}  // namespace sonora::native
