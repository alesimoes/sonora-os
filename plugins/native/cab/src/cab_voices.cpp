// SPDX-License-Identifier: GPL-3.0-or-later
//
// How a cabinet here is made (cab_voices.h). The same small-signal picture as
// cab_builtin.cpp, whose references hold here too (Small 1972; Beranek and
// Mellow 2012): a box resonance as a second-order high-pass, cone break-up
// as a few bells, and the fall above 5 kHz as two low-passes. What tells the
// classes apart:
// - an open back lets the rear wave round to the front, which takes the lows
//   away early and with a low Q, and leaves a hollow in the low mids;
// - a closed 4x12 keeps them, with a resonance above its corner;
// - a small stiff cone breaks up higher than a 12-inch one, a bass
//   cabinet's sooner and with less of it.
// Two early reflections, the floor and the box or a neighbouring cone, put
// the fine comb on it that no bell does.
//
// A microphone is its published kind of response (moving coil: a presence
// rise; ribbon: flat and falling, with the most proximity effect; large
// moving coil: full lows, scooped low mids), and its place a tilt: the cap
// beams the highs, the cone away from it does not. Every figure is a
// voicing choice of ours inside those classes.
#include "cab_voices.h"

#include <cmath>
#include <cstddef>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/cab.h"

namespace sonora::native::cab {

namespace {

using dsp::FilterSpec;
using dsp::Shape;

struct Reflection {
    double ms, gain;
};

struct CabinetSpec {
    FilterSpec section[8];
    Reflection reflection[2];
};

// In the order of the "cabinet" choices.
const CabinetSpec kCabinets[kCabinetCount] = {
    // 1x12 open
    {{{Shape::HighPass, 105.0, 0.75, 0.0}, {Shape::Peak, 210.0, 1.0, 2.0}, {Shape::Peak, 520.0, 1.2, -3.5},
      {Shape::Peak, 1500.0, 2.0, -1.5}, {Shape::Peak, 2500.0, 1.6, 4.5}, {Shape::Peak, 3800.0, 3.0, 2.5},
      {Shape::LowPass, 5200.0, 1.0, 0.0}, {Shape::LowPass, 7500.0, 0.7, 0.0}},
     {{1.10, 0.16}, {2.60, -0.09}}},
    // 2x12 open
    {{{Shape::HighPass, 92.0, 0.80, 0.0}, {Shape::Peak, 180.0, 1.0, 1.5}, {Shape::Peak, 450.0, 1.0, -3.0},
      {Shape::Peak, 1250.0, 2.2, 1.5}, {Shape::Peak, 2800.0, 1.4, 4.5}, {Shape::Peak, 4300.0, 2.8, 3.0},
      {Shape::LowPass, 5800.0, 1.0, 0.0}, {Shape::LowPass, 8000.0, 0.7, 0.0}},
     {{0.72, 0.18}, {1.90, -0.12}}},
    // 4x10 open: smaller cones, break-up higher and wider
    {{{Shape::HighPass, 100.0, 0.80, 0.0}, {Shape::Peak, 240.0, 0.9, 1.5}, {Shape::Peak, 600.0, 1.0, -2.5},
      {Shape::Peak, 1700.0, 1.8, 2.0}, {Shape::Peak, 3300.0, 1.3, 5.0}, {Shape::Peak, 5000.0, 2.5, 2.5},
      {Shape::LowPass, 6400.0, 1.0, 0.0}, {Shape::LowPass, 8800.0, 0.7, 0.0}},
     {{0.58, 0.17}, {1.55, -0.11}}},
    // 4x12 closed, vintage: a woody middle, an early roll-off
    {{{Shape::HighPass, 88.0, 1.10, 0.0}, {Shape::Peak, 125.0, 1.4, 2.5}, {Shape::Peak, 420.0, 0.9, -3.5},
      {Shape::Peak, 1300.0, 1.8, 1.5}, {Shape::Peak, 2300.0, 1.5, 5.0}, {Shape::Peak, 3700.0, 3.2, 2.0},
      {Shape::LowPass, 4900.0, 1.0, 0.0}, {Shape::LowPass, 6600.0, 0.7, 0.0}},
     {{0.66, 0.15}, {1.45, -0.12}}},
    // 4x12 closed, modern: deeper box, scooped, a higher and harder presence
    {{{Shape::HighPass, 78.0, 1.20, 0.0}, {Shape::Peak, 110.0, 1.3, 3.5}, {Shape::Peak, 480.0, 0.8, -5.0},
      {Shape::Peak, 1700.0, 2.0, 1.0}, {Shape::Peak, 3100.0, 1.6, 5.5}, {Shape::Peak, 4500.0, 3.0, 2.0},
      {Shape::LowPass, 5400.0, 1.1, 0.0}, {Shape::LowPass, 7200.0, 0.7, 0.0}},
     {{0.70, 0.14}, {1.60, -0.10}}},
    // 8x10 sealed bass
    {{{Shape::HighPass, 58.0, 0.85, 0.0}, {Shape::Peak, 95.0, 1.0, 2.0}, {Shape::Peak, 380.0, 0.8, -3.0},
      {Shape::Peak, 900.0, 1.4, 1.5}, {Shape::Peak, 1900.0, 1.3, 3.5}, {Shape::Peak, 3100.0, 2.5, 1.5},
      {Shape::LowPass, 4200.0, 0.9, 0.0}, {Shape::LowPass, 6000.0, 0.7, 0.0}},
     {{0.85, 0.12}, {2.10, -0.08}}},
};

const FilterSpec kMics[kMicCount][3] = {
    // Dynamic
    {{Shape::LowShelf, 160.0, 0.7, 1.5}, {Shape::Peak, 5200.0, 1.1, 4.5}, {Shape::LowPass, 14000.0, 0.7, 0.0}},
    // Ribbon
    {{Shape::LowShelf, 220.0, 0.7, 4.0}, {Shape::HighShelf, 4200.0, 0.7, -4.5}, {Shape::LowPass, 13000.0, 0.7, 0.0}},
    // Large dynamic
    {{Shape::LowShelf, 110.0, 0.7, 3.0}, {Shape::Peak, 480.0, 0.8, -3.5}, {Shape::Peak, 4200.0, 1.2, 3.0}},
};

const FilterSpec kPositions[kPositionCount][2] = {
    // Cap
    {{Shape::HighShelf, 2400.0, 0.7, 3.5}, {Shape::LowShelf, 250.0, 0.7, -1.0}},
    // Cap edge: the reference
    {{Shape::Peak, 1000.0, 0.7, 0.0}, {Shape::Peak, 1000.0, 0.7, 0.0}},
    // Cone
    {{Shape::HighShelf, 1900.0, 0.7, -5.0}, {Shape::LowShelf, 250.0, 0.7, 1.5}},
};

constexpr std::size_t kSections = 8 + 3 + 2;
constexpr double kSeconds = 0.060;
constexpr double kFadeSeconds = 0.010;

// Average power gain over 100 Hz to 5 kHz, 24 points an octave.
double band_power(const dsp::BiquadCoeffs* c) {
    double sum = 0.0;
    int count = 0;
    for (double f = 100.0; f <= 5000.0; f *= std::exp2(1.0 / 24.0)) {
        double p = 1.0;
        for (std::size_t k = 0; k < kSections; ++k) p *= std::norm(dsp::response(c[k], f, kBuiltinRate));
        sum += p;
        ++count;
    }
    return sum / count;
}

}  // namespace

std::vector<float> cabinet_response(std::uint32_t cabinet, std::uint32_t mic, std::uint32_t position) {
    const CabinetSpec& box = kCabinets[cabinet >= 1 && cabinet <= kCabinetCount ? cabinet - 1 : 0];
    const FilterSpec* const microphone = kMics[mic < kMicCount ? mic : 0];
    const FilterSpec* const place = kPositions[position < kPositionCount ? position : 0];
    dsp::BiquadCoeffs c[kSections];
    dsp::BiquadState state[kSections];
    std::size_t n = 0;
    for (const FilterSpec& s : box.section) c[n++] = dsp::design_matched(s, kBuiltinRate);
    for (std::size_t k = 0; k < 3; ++k) c[n++] = dsp::design_matched(microphone[k], kBuiltinRate);
    for (std::size_t k = 0; k < 2; ++k) c[n++] = dsp::design_matched(place[k], kBuiltinRate);

    const double level = 1.0 / std::sqrt(band_power(c));
    const auto frames = static_cast<std::size_t>(std::lround(kSeconds * kBuiltinRate));
    const auto fade = static_cast<std::size_t>(std::lround(kFadeSeconds * kBuiltinRate));
    std::vector<double> direct(frames, 0.0);
    for (std::size_t i = 0; i < frames; ++i) {
        double v = i == 0 ? level : 0.0;
        for (std::size_t k = 0; k < kSections; ++k) v = state[k].tick(c[k], v);
        direct[i] = v;
    }
    std::vector<float> h(frames, 0.0f);
    for (std::size_t i = 0; i < frames; ++i) {
        double v = direct[i];
        for (const Reflection& r : box.reflection) {
            const auto late = static_cast<std::size_t>(std::lround(r.ms * 1e-3 * kBuiltinRate));
            if (i >= late) v += r.gain * direct[i - late];
        }
        if (i + fade >= frames) {
            // Raised cosine to zero over the last 10 ms: no step at the cut.
            const double u = static_cast<double>(frames - i) / static_cast<double>(fade);
            v *= 0.5 - 0.5 * std::cos(dsp::kPi * u);
        }
        h[i] = static_cast<float>(v);
    }
    return h;
}

}  // namespace sonora::native::cab
