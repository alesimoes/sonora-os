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
//   It divides by all of the drive, so once the stage saturates it turns the
//   track down: 8 dB at a drive of 24 dB, 20 dB at 36 (measured on pink
//   noise). Level match is what sees that.
// - Level match: the processed signal is brought to the level of its input, as
//   measured (common/dsp level_match.h), never over the input's peak, ahead of
//   Output and mix. Off by default, so a saved session plays as it did; a new
//   insert starts with it on (common/model insert_start.h).
// - Output, mix: after the stage. The dry signal is delayed by the
//   oversampler's latency, so mixing never combs.
// - Quality: the oversampling factor. Reconfigures and changes latency
//   (ADR-0011 §1.5), so it is not automatable. "off" (the default; index 3
//   so saved sessions keep theirs) runs at the session rate: no latency,
//   more aliasing than eco.
//
// The stage inverts, as every common-cathode stage does; the processor
// inverts back, so a mix of dry and processed never cancels.
//
// Its output is normalised by the stage's small-signal gain at 1 kHz, so
// unity drive with auto level on is unity gain for a quiet signal.
//
// - Noise, hum (slice 5): the stage's own thermal and shot noise and the
//   supply's ripple at its output, each from the circuit (common/dsp
//   triode.h, small_signal_noise; supply.h), digitally silent at 0 %, the
//   default until the owner rules on ADR-0011 "For the owner" item 7, and
//   at the modelled circuit's level at tube::kModelledLevelPercent (10 %).
//   Above that the control exaggerates them, to +60 dB (noise) and +80 dB
//   (hum) at 100 %: one quiet stage's own noise is about -117 dBFS and its
//   hum -131 dBFS, which nobody hears, and until 2026-12-27 that was the
//   top of the control (the audit: "inaudible at 100 %"). 100 % is now
//   about -57 dBFS of noise and -51 dBFS of hum, the floor of a hot chain
//   of old stages. The law is a power of the control (tube::noise_gain,
//   tube::hum_gain), so the lower half stays fine. A session saved with
//   either above 0 % plays it louder than before; none was audible.
//   The noise is added after the drive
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
    kLevelMatch,
    kParamCount,
};
// Oversampling factor of each quality choice.
constexpr std::uint32_t kFactors[] = {2, 4, 8, 1};

// Noise and hum: the control at which each is at the modelled circuit's
// level, and the linear gain on that level for a control position p in
// 0..1 (percent / 100). 1 at p = 0.1; 1000 (+60 dB) and 10000 (+80 dB) at
// p = 1.
constexpr float kModelledLevelPercent = 10.0f;
constexpr double noise_gain(double p) noexcept { return 1000.0 * p * p * p; }
constexpr double hum_gain(double p) noexcept { return 10000.0 * (p * p) * (p * p); }
}  // namespace tube

}  // namespace sonora::native
