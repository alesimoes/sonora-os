// SPDX-License-Identifier: GPL-3.0-or-later
//
// Transformer (ADR-0011 §3.3, stage N2 slice 3): the iron of a line or
// output transformer as an insert, the colour an analog signal path adds
// when a transformer sits between a source and a load. The model is
// common/dsp's OutputStage with a stiff, effectively unclipped driver:
// a source resistance Rs feeding the primary, a load RL, and the
// magnetising branch as a Jiles-Atherton core, solved per sample. There is
// no oversampling: the flux is the integral of the voltage, so the core's
// nonlinearity is a function of a low-passed quantity and the harmonics it
// makes stand near the bass (tests/suite.cpp measures the aliasing).
//
//   input -> drive -> [Rs, core || RL] -> 1 / (drive g) -> output
//
// What the parameters mean:
// - Drive: 0 to 24 dB ahead of the circuit, divided out again after it, so
//   the small-signal gain is unity at every drive and drive only moves how
//   much of the signal's flux the core sees.
// - Core: three iron sizes. Each has a low-field corner frequency (where the
//   magnetising inductance takes half the current) and a saturation flux
//   (volt-seconds); a smaller core has a higher corner and saturates sooner.
//   The numbers are ours, generic, not a particular make. 1.0 FS stands for
//   100 V at the primary, so the saturation flux sets the frequency below
//   which full scale saturates the core: the flux is V / (2 pi f).
// - Saturation: how the iron leaves its linear region. Hard is a closed core of
//   high-permeability steel: past the knee the magnetising inductance all but
//   vanishes, and at 60 Hz 3 dB of drive separate 2 % of distortion from 25 %,
//   with the fundamental falling 3 to 8 dB. Soft is the same core with an air
//   gap: the inductance past the knee is a tenth to a third of the small-signal
//   one instead of a thousandth, so the distortion rises gradually and the
//   fundamental stays. Computed for the line core on a -6 dBFS, 60 Hz sine
//   (a transcription of the core's equations at 48 kHz): 0.7 % at drive 0, 1.1 at 12, 4.8 at
//   18, 6.1 at 24, the fundamental within 0.6 dB. Hard is the default, so a
//   saved session plays as it did; a new insert starts soft (common/model
//   insert_start.h). Reconfigures.
// - Mix: dry against the iron.
// - Output: a plain gain after the circuit, on the mix.
//
// Not modelled here: leakage inductance and winding capacitance (the top end
// is flat), the driver's own distortion, and winding resistance's heating.
// Latency is zero in every configuration.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_transformer();

// The analytic response the editor draws: the static transfer curve and the
// harmonics 2 to 8 of a 60 Hz sine, from the core the processor runs
// (response.h, ADR-0272).
const ResponseModel* transformer_response() noexcept;

namespace transformer {
enum : std::uint32_t {
    kBypass = 0,
    kDrive,
    kCore,
    kOutput,
    kKnee,
    kMix,
    kParamCount,
};
// The cores: low-field corner (Hz, with the circuit's Rs || RL across the
// winding) and saturation flux (V s). Shared with the suite, which computes
// the expected response and onset from them.
struct CoreSpec {
    const char* id;
    double corner_hz;
    double flux_vs;
};
constexpr CoreSpec kCores[] = {{"small", 30.0, 0.25}, {"line", 12.0, 0.6}, {"large", 5.0, 1.2}};
constexpr double kVoltsPerUnit = 100.0;
constexpr double kRSource = 600.0;
constexpr double kRLoad = 10000.0;
}  // namespace transformer

}  // namespace sonora::native
