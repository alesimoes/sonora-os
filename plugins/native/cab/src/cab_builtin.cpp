// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cabinet's built-in response (cab.h, make_cab_builtin): what the plugin
// plays until its "ir" slot names a file. Synthesised here from a loudspeaker
// model, so nothing is recorded, measured from a product or shipped as a
// file, and there is no capture card to keep: the source is this file, under
// the suite's own licence.
//
// The model is the textbook small-signal picture of a guitar loudspeaker in a
// closed box, as a minimum-phase cascade:
// - Below the box resonance the system is a second-order high-pass whose
//   corner and Q are the closed box's (R. H. Small, "Closed-Box Loudspeaker
//   Systems, Part 1: Analysis", J. Audio Eng. Soc. 20(10), 1972): 95 Hz with
//   Qtc 1.1, the slightly underdamped alignment of a 4x12-size sealed
//   cabinet, which gives the +1 dB of "thump" just above the corner.
// - Above the piston range a 12-inch paper cone stops moving as one piece:
//   its first break-up modes raise the on-axis response by several dB
//   between 2 and 4 kHz, and above them the output falls at about 24 dB per
//   octave, the cone's mass and the voice coil's inductance together (L. L.
//   Beranek and T. J. Mellow, "Acoustics: Sound Fields and Transducers",
//   2012, ch. 6 and 7). Here: bells of +4 dB at 2.6 kHz and +2 dB at 3.9 kHz,
//   and two second-order low-passes at 5.2 and 6.8 kHz.
// - Between the two, the shallow dip around 400 Hz of a cone driver in a
//   box whose front panel is about a wavelength wide there.
//
// Each section is a matched design (biquad.h, Vicanek 2016), run at 96 kHz:
// twice the highest session rate's audio band, so nothing in the audible
// range is bent toward Nyquist, and the cabinet's own resampler brings the
// response to the session rate like any file. The level is set so 1 kHz
// passes at 0 dB. 60 ms, the last 10 faded: the 95 Hz resonance is 60 dB
// down after 25.
#include <cmath>
#include <cstddef>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/cab.h"

namespace sonora::native::cab {

namespace {

const dsp::FilterSpec kSections[] = {
    {dsp::Shape::HighPass, 95.0, 1.1, 0.0},
    {dsp::Shape::Peak, 400.0, 0.8, -3.0},
    {dsp::Shape::Peak, 2600.0, 1.6, 4.0},
    {dsp::Shape::Peak, 3900.0, 3.0, 2.0},
    {dsp::Shape::LowPass, 5200.0, 1.0, 0.0},
    {dsp::Shape::LowPass, 6800.0, 0.7, 0.0},
};
constexpr std::size_t kSectionCount = sizeof kSections / sizeof kSections[0];
constexpr double kSeconds = 0.060;
constexpr double kFadeSeconds = 0.010;
constexpr double kReferenceHz = 1000.0;

}  // namespace

std::vector<float> builtin_response() {
    dsp::BiquadCoeffs c[kSectionCount];
    dsp::BiquadState state[kSectionCount];
    double at_reference = 1.0;
    for (std::size_t k = 0; k < kSectionCount; ++k) {
        c[k] = dsp::design_matched(kSections[k], kBuiltinRate);
        at_reference *= std::abs(dsp::response(c[k], kReferenceHz, kBuiltinRate));
    }
    const auto frames = static_cast<std::size_t>(std::lround(kSeconds * kBuiltinRate));
    const auto fade = static_cast<std::size_t>(std::lround(kFadeSeconds * kBuiltinRate));
    std::vector<float> h(frames, 0.0f);
    for (std::size_t n = 0; n < frames; ++n) {
        double v = n == 0 ? 1.0 / at_reference : 0.0;
        for (std::size_t k = 0; k < kSectionCount; ++k) v = state[k].tick(c[k], v);
        if (n + fade >= frames) {
            // Raised cosine to zero over the last 10 ms: no step at the cut.
            const double u = static_cast<double>(frames - n) / static_cast<double>(fade);
            v *= 0.5 - 0.5 * std::cos(dsp::kPi * u);
        }
        h[n] = static_cast<float>(v);
    }
    return h;
}

}  // namespace sonora::native::cab
