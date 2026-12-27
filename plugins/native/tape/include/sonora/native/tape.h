// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tape: record and playback through magnetic tape (ADR-0011 §6, N2
// slice 4), from the published physics (common/dsp tape.h cites each law).
//
//   input -> drive -> record pre-emphasis -> Jiles-Atherton hysteresis
//         -> playback de-emphasis (exact inverse) -> head gap and spacing
//         loss -> [oversampler down] -> head bump -> [wow and flutter]
//         -> output
//
// What the parameters mean, measured by tests/suite.cpp:
// - Drive: the record level. At 0 dB a full-scale input drives the tape
//   into mild compression; towards +24 dB the third harmonic rises and
//   the high frequencies, pre-emphasised, saturate first.
// - Speed: 7.5, 15 or 30 in/s. Sets the head's gap and spacing loss, the
//   head bump's frequency and the equalisation time constant.
// - EQ: NAB or IEC record and playback time constants (30 in/s is AES
//   17.5 us for both). The linear response is flat whichever is chosen,
//   by construction; the choice moves where the tape saturates.
// - Head bump: 0 to 100 %, the low-frequency ripple of the playback head
//   (up to 3 dB), at the frequency the speed gives.
// - Motion, wow, flutter: with motion on, the playback is read through a
//   delay modulated by a 0.6 Hz sine (wow) and a 9 Hz sine (flutter); the
//   amounts are the peak speed deviation of each, in percent. Motion
//   changes the latency (a fixed delay that holds the swing), so it
//   reconfigures; off, there is no delay at all.
// - Quality: the oversampling of the nonlinearity (2x, 4x, 8x), with its
//   latency; "off" (index 3 so that saved sessions keep their index) runs
//   at the session rate with no latency, and aliases more than eco. A new
//   instance opens in standard, 4x (ADR-0369); a session saved before it keeps what
//   it stored. Reconfigures.
// - Line-up: the digital level of 0 VU, -18 (as before), -15, -12 or -9
//   dBFS. The tape sees the signal that much lower and the output gives it
//   back, so a hot track has headroom at the same loudness.
// - Drive/output link: Output also takes back Drive's change from its 6 dB
//   default, so settings are compared at about the same level.
// - Voicing: Classic is the model as it was before ADR-0369, bit for bit
//   (a saved session without the parameter loads Classic, so a mix already
//   made does not change); Open (a new instance) adds the bias asymmetry
//   that gives even and odd harmonics together, a narrower loop, a lighter
//   pre-emphasis and a soft ceiling (common/dsp tape_voicing.h). Reconfigures.
//
// Not yet (planning/BACKLOG.md): tape hiss and the level of the machine's
// own noise, print-through, bias and its own level as parameters, the
// record-head gap loss, azimuth and stereo crosstalk, and a drift component
// of the speed.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_tape();

// The analytic response the editor draws: the static transfer curve and the
// harmonics 2 to 8 of a 1 kHz sine, from the hysteresis the processor runs
// (response.h, ADR-0272).
const ResponseModel* tape_response() noexcept;

namespace tape {
enum : std::uint32_t {
    kBypass = 0,
    kDrive,
    kOutput,
    kSpeed,
    kEq,
    kBump,
    kMotion,
    kWow,
    kFlutter,
    kQuality,
    kVoicing,
    kLineup,
    kLink,
    kParamCount,
};
constexpr std::uint32_t kFactors[] = {2, 4, 8, 1};
// Classic's field per unit of input after drive, in units of the model's a: 0
// dBFS at 0 dB drive reaches H = 2 a, where the Langevin curve is 20 % under
// its tangent. Open's is TapeVoicing::field_scale. Shared with the analytic
// response (tape_response.cpp).
constexpr double kFieldScale = 2.0;
// One line-up step, and the Drive the link holds level against.
constexpr double kLineupStepDb = 3.0;
constexpr double kLinkDriveDb = 6.0;
// Frequencies of the two motion sines (Hz).
constexpr double kWowHz = 0.6;
constexpr double kFlutterHz = 9.0;
// The ends of the wow and flutter ranges (percent peak speed deviation).
constexpr double kWowMaxPercent = 0.3;
constexpr double kFlutterMaxPercent = 0.2;
}  // namespace tape

}  // namespace sonora::native
