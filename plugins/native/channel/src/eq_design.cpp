// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one case common/dsp's matched shelf cannot hold. Its numerator matches
// the analog shelf at DC, f0 and 2 f0; for a high shelf at 44.1 and 48 kHz
// with f0 above about 11 kHz and Q above 3, no minimum phase numerator does,
// and the clamp leaves a zero at Nyquist (a cut), or a pole on the unit circle
// (a boost, +80 dB at Nyquist that rings for ever). There the same matched
// poles take a numerator matched at DC, f0 and Nyquist instead (M. Vicanek,
// "Matched Second Order Digital Filters", 2016, eqs. 25-29): stable, and
// still exact at the marked frequency.
#include <cmath>

#include "eq_design.h"
#include "sonora/dsp/math.h"

namespace sonora::native::channel {

namespace {

// Past this ratio (9 dB) to the analog gain at Nyquist, the match has failed.
constexpr double kNyquistTolerance = 2.818;

// |H|^2 of the cookbook high shelf at x = f / f0 (dsp::analog_prototype).
double shelf_power(const dsp::FilterSpec& s, double x) noexcept {
    const double a = std::pow(10.0, s.gain_db / 40.0), damp = std::sqrt(a) * x / s.q;
    const double nr = a * (1.0 - a * x * x), ni = a * damp;
    const double dr = a - x * x;
    return (nr * nr + ni * ni) / (dr * dr + damp * damp);
}

}  // namespace

dsp::BiquadCoeffs design_section(const dsp::FilterSpec& spec, double rate) noexcept {
    const dsp::BiquadCoeffs c = dsp::design_matched(spec, rate);
    if (spec.shape != dsp::Shape::HighShelf) return c;
    const double x_nyquist = 0.5 * rate / spec.freq_hz;
    const double want = std::sqrt(shelf_power(spec, x_nyquist));
    const double got = std::fabs((c.b0 - c.b1 + c.b2) / (1.0 - c.a1 + c.a2));
    if (got <= want * kNyquistTolerance && got * kNyquistTolerance >= want) return c;

    // Designed as a cut, whose poles the matched design never inverts; a boost
    // is its exact reciprocal.
    dsp::FilterSpec cut = spec;
    cut.gain_db = -std::fabs(spec.gain_db);
    const dsp::BiquadCoeffs poles = dsp::design_matched(cut, rate);
    const double a1 = poles.a1, a2 = poles.a2;
    const double s = std::sin(dsp::kPi * spec.freq_hz / rate);
    const double p1 = s * s, p0 = 1.0 - p1, p2 = 4.0 * p0 * p1;
    const double A0 = (1.0 + a1 + a2) * (1.0 + a1 + a2), A1 = (1.0 - a1 + a2) * (1.0 - a1 + a2);
    const double B0 = A0 * shelf_power(cut, 0.0), B1 = A1 * shelf_power(cut, x_nyquist);
    const double B2 = (shelf_power(cut, 1.0) * (A0 * p0 + A1 * p1 - 4.0 * a2 * p2) - B0 * p0 - B1 * p1) / p2;

    const double r0 = std::sqrt(B0), r1 = std::sqrt(B1), w = 0.5 * (r0 + r1);
    const double disc = w * w + B2;
    const double b0 = 0.5 * (w + std::sqrt(disc > 0.0 ? disc : 0.0));
    const double b1 = 0.5 * (r0 - r1), b2 = -B2 / (4.0 * b0);
    if (spec.gain_db <= 0.0) return {b0, b1, b2, a1, a2};
    return {1.0 / b0, a1 / b0, a2 / b0, b1 / b0, b2 / b0};
}

}  // namespace sonora::native::channel
