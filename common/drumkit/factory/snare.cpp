// SPDX-License-Identifier: GPL-3.0-or-later
//
// A synthesised snare, weighted to the body. What is known in general: head
// modes from a fundamental around 150-250 Hz, spaced like a circular
// membrane's (ratios 1, 1.59, 2.14, 2.30; Fletcher and Rossing, "The Physics
// of Musical Instruments", 2nd ed., ch. 18), the two heads coupled through the
// air giving a second strong mode under 400 Hz, the wires a broad noise of a
// few kilohertz that outlasts the stick's click. The body is kept well above
// the wires on purpose: a thin snare has no pressure.
#include "synth.h"

namespace sonora::drumkit::factory {

namespace {

constexpr double kSeconds = 0.45;
constexpr double kFundamentalHz = 184.0;

struct Mode {
    double hz, gain, tau_s;
};
constexpr Mode kModes[] = {
    {kFundamentalHz, 1.0, 0.095},  // (0,1)
    {kFundamentalHz * 1.59, 0.62, 0.070},
    {332.0, 0.55, 0.075},  // the coupled heads' upper mode
    {kFundamentalHz * 2.14, 0.30, 0.055},
    {kFundamentalHz * 2.30, 0.18, 0.045},
};

}  // namespace

std::vector<float> render_snare(const Stroke& stroke, double peak) {
    const double h = stroke.hardness;
    const double tune = 1.0 + 0.004 * (static_cast<double>(stroke.round_robin % 3) - 1.0);
    Noise wires_noise(stroke.seed);
    Noise stick_noise(stroke.seed * 2654435761u);
    Filter wires_hp(dsp::Shape::HighPass, 1500.0);
    Filter wires_lp(dsp::Shape::LowPass, 7000.0 + 3000.0 * h);
    Filter wires_presence(dsp::Shape::BandPass, 4500.0, 0.8);
    Filter stick_bp(dsp::Shape::BandPass, 3800.0, 1.2);

    std::vector<float> out(static_cast<std::size_t>(kSeconds * kRate));
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;

        double head = 0.0;
        for (const Mode& m : kModes) {
            const double f = m.hz * tune;
            // The upper modes speak with the stroke's force.
            const double g = m.hz == kFundamentalHz ? m.gain : m.gain * (0.7 + 0.3 * h);
            head += g * std::sin(bent_phase(t, f, f * 0.12 * h, 0.012)) * envelope(t, 0.0006, m.tau_s);
        }
        // The punch: a fast falling thump under the fundamental.
        const double thump = std::sin(bent_phase(t, 150.0 * tune, 90.0 * h, 0.009)) * envelope(t, 0.0005, 0.028);
        const double body = drive(0.5 * head + 0.45 * thump, 1.4 + 0.8 * h);

        // The wires answer the bottom head a moment after the stroke.
        const double band = wires_lp.tick(wires_hp.tick(wires_noise.next()));
        const double wires = (band + 0.5 * wires_presence.tick(band)) * envelope(t, 0.003, 0.085 + 0.025 * h);
        const double stick = stick_bp.tick(stick_noise.next()) * envelope(t, 0.00025, 0.0025);

        out[i] = static_cast<float>(body + (0.35 + 0.25 * h) * wires + (0.3 + 0.6 * h) * stick);
    }
    finish(out, 0.15, peak);
    return out;
}

}  // namespace sonora::drumkit::factory
