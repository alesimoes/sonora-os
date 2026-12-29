// SPDX-License-Identifier: GPL-3.0-or-later
#include "cab_curve.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "cab_cuts.h"
#include "cab_voices.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/native/cab.h"

namespace sonora::native::cab {

bool voiced_magnitude_db(const CabSetup& s, const float* hz, float* db, std::uint32_t n) noexcept {
    try {
        // As cab.cpp plays them: three microphones and three places.
        const std::vector<float> h = cabinet_response(s.cabinet, s.mic < 3 ? s.mic : 0,
                                                           s.position < 3 ? s.position : 2);
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::complex<double> step = std::polar(1.0, -2.0 * dsp::kPi * hz[i] / kBuiltinRate);
            std::complex<double> turn = 1.0, sum = 0.0;
            for (const float tap : h) {
                sum += static_cast<double>(tap) * turn;
                turn *= step;
            }
            db[i] = static_cast<float>(20.0 * std::log10(std::max(std::abs(sum), 1e-10)));
        }
        return true;
    } catch (...) {
        return false;  // out of memory: no line rather than a wrong one
    }
}

void add_cuts(double low_hz, double high_hz, double rate, const float* hz, float* db, std::uint32_t n) noexcept {
    const auto add = [&](dsp::Shape shape, double corner) {
        const dsp::BiquadCoeffs c = dsp::design_matched({shape, corner, 0.7071067811865476, 0.0}, rate);
        for (std::uint32_t i = 0; i < n; ++i) {
            const double at = std::min(static_cast<double>(hz[i]), 0.499 * rate);
            db[i] += static_cast<float>(20.0 * std::log10(std::max(std::abs(dsp::response(c, at, rate)), 1e-10)));
        }
    };
    if (low_hz > CabCuts::kLowOffHz * 1.001) add(dsp::Shape::HighPass, low_hz);
    if (high_hz < CabCuts::kHighOffHz * 0.999) add(dsp::Shape::LowPass, high_hz);
}

}  // namespace sonora::native::cab
