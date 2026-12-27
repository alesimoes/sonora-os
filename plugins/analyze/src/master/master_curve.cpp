// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_curve.h"

#include <cmath>

#include "master_analyser.h"

namespace sonora::analyze::master {
namespace {

double interpolate_knots(double hz) {
    const double x = std::log2(hz);
    if (x <= std::log2(kKnotHz.front())) return kKnotDb.front();
    for (int i = 0; i + 1 < kCurveKnots; ++i) {
        const double x0 = std::log2(kKnotHz[i]), x1 = std::log2(kKnotHz[i + 1]);
        if (x <= x1) return kKnotDb[i] + (kKnotDb[i + 1] - kKnotDb[i]) * (x - x0) / (x1 - x0);
    }
    return kKnotDb.back();
}

// Mean of 500 Hz to 2 kHz subtracted: the curve says nothing about loudness.
void anchor(std::array<double, kThirdOctaveBands>& db) {
    double sum = 0.0;
    int n = 0;
    for (int b = 0; b < kThirdOctaveBands; ++b)
        if (kThirdOctaveHz[b] >= 500.0 && kThirdOctaveHz[b] <= 2000.0) {
            sum += db[b];
            ++n;
        }
    for (double& v : db) v -= sum / n;
}

}  // namespace

SpectralTarget sonora_curve() {
    SpectralTarget t;
    t.source = CurveSource::Sonora;
    for (int b = 0; b < kThirdOctaveBands; ++b) t.band_db[b] = interpolate_knots(kThirdOctaveHz[b]);
    anchor(t.band_db);
    return t;
}

bool reference_curve(const StereoBuffer& reference, const std::string& name, SpectralTarget& out,
                     std::string& error) {
    std::array<double, kThirdOctaveBands> shape{};
    std::array<bool, kThirdOctaveBands> valid{};
    if (!third_octave_shape(reference, shape, valid, error)) return false;
    const SpectralTarget fallback = sonora_curve();
    SpectralTarget t;
    t.source = CurveSource::Reference;
    t.reference_name = name;
    for (int b = 0; b < kThirdOctaveBands; ++b) t.band_db[b] = valid[b] ? shape[b] : fallback.band_db[b];
    anchor(t.band_db);
    out = std::move(t);
    return true;
}

void set_low_end(MasterLowEnd low_end, SpectralTarget& curve, MasterDiagnosis& mix) {
    if (low_end == MasterLowEnd::Curve) return;
    for (int b = 0; b < kThirdOctaveBands && kThirdOctaveHz[b] <= 125.0; ++b) {
        if (!mix.band_valid[b]) continue;
        // The extra weight tapers off above 80 Hz: it is the bottom, not the mud.
        const double taper = kThirdOctaveHz[b] <= 80.0 ? 1.0 : kThirdOctaveHz[b] <= 100.0 ? 0.75 : 0.5;
        double raise = std::fmin(kLowKeepMaxDb, std::fmax(0.0, mix.deviation_db[b]));
        if (low_end == MasterLowEnd::More) raise += kLowMoreDb * taper;
        curve.band_db[b] += raise;
        mix.deviation_db[b] -= raise;
    }
}

}  // namespace sonora::analyze::master
