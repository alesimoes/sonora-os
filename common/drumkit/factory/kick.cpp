// SPDX-License-Identifier: GPL-3.0-or-later
//
// A synthesised kick. What is known in general about the instrument: a low
// fundamental around 40-80 Hz that starts higher and falls as the struck head
// relaxes (Fletcher and Rossing, "The Physics of Musical Instruments", 2nd
// ed., ch. 18), a knock an octave above it, and a short beater click in the
// low kilohertz.
#include "synth.h"

namespace sonora::drumkit::factory {

namespace {

constexpr double kSeconds = 0.6;
constexpr double kSubHz = 52.0;
constexpr double kPunchHz = 112.0;

}  // namespace

std::vector<float> render_kick(const Stroke& stroke, double peak) {
    const double h = stroke.hardness;
    // Round robins: the same drum struck again, within half a percent.
    const double tune = 1.0 + 0.004 * (static_cast<double>(stroke.round_robin % 3) - 1.0);
    Noise noise(stroke.seed);
    Filter click_hp(dsp::Shape::HighPass, 1800.0);
    Filter click_lp(dsp::Shape::LowPass, 4500.0 + 2500.0 * h);

    std::vector<float> out(static_cast<std::size_t>(kSeconds * kRate));
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;

        // Sub: a fast fall for the attack and a slow one for the "boom".
        const double phase = bent_phase(t, kSubHz * tune, 110.0 + 50.0 * h, 0.016) +
                             kTwoPi * 9.0 * 0.12 * (1.0 - std::exp(-t / 0.12));
        const double sub = std::sin(phase) * envelope(t, 0.0008, 0.17);
        const double punch = std::sin(bent_phase(t, kPunchHz * tune, 45.0, 0.01)) * envelope(t, 0.001, 0.045);
        const double body = drive(0.85 * sub + 0.35 * punch, 1.2 + 0.6 * h);

        const double snap = click_lp.tick(click_hp.tick(noise.next())) * envelope(t, 0.00025, 0.0028);
        const double beater = std::sin(kTwoPi * 3100.0 * tune * t) * envelope(t, 0.0002, 0.0016);
        const double click = (0.15 + 0.35 * h) * (snap + 0.7 * beater);

        out[i] = static_cast<float>(body + click);
    }
    finish(out, 0.2, peak);
    return out;
}

}  // namespace sonora::drumkit::factory
