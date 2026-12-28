// SPDX-License-Identifier: GPL-3.0-or-later
#include "air_bands.h"

#include <cmath>

namespace sonora::native::air {

double section_q(int band, double manual, double knob_q) noexcept {
    const double classic = kClassicQ[band];
    if (manual <= 0.0) return classic;
    if (manual >= 1.0) return knob_q;
    return classic * std::pow(knob_q / classic, manual);
}

dsp::BiquadCoeffs section(int band, double gain_db, double q, double air_hz, double sample_rate,
                          const ShelfDesigner& shelves) noexcept {
    if (band < kBells)
        return dsp::design_bilinear({dsp::Shape::Peak, kBandHz[band], q, gain_db}, sample_rate);
    return shelves.design(band == kBells ? kBandHz[kBells] : air_hz, q, gain_db);
}

}  // namespace sonora::native::air
