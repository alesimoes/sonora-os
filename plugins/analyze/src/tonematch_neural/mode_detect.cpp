// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>

#include "reference_prep.h"
#include "sonora/stems/separators.h"

namespace sonora::analyze::neural {
namespace {

// Calibrated on the suite's synthetic stems and mixes (tests/test_tonematch_neural_prep.cpp
// prints the figures): a plucked-string stem measures well above both,
// a drum-and-bass bed below. The bar is a heuristic by design.
constexpr double kMinHarmonicRatio = 0.80;
constexpr double kMaxLowBandRatio = 0.02;

double energy(const std::vector<float>& x) {
    double s = 0.0;
    for (float v : x) s += double(v) * double(v);
    return s;
}

// Four one-poles at 50 Hz, about 24 dB/octave: a guitar's lowest string
// (82 Hz) is some 22 dB down, a bass or a kick is not.
double low_band_energy(const std::vector<float>& x, double rate) {
    const double a = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * 50.0 / rate);
    double y[4] = {0.0, 0.0, 0.0, 0.0};
    double s = 0.0;
    for (float v : x) {
        double in = double(v);
        for (double& st : y) {
            st += a * (in - st);
            in = st;
        }
        s += in * in;
    }
    return s;
}

}  // namespace

bool measure_dominance(const MonoBuffer& region, Dominance& out, std::string& error) {
    using sonora::stems::StemKind;
    if (region.samples.empty()) {
        error = "tonematch-neural: the reference region is empty";
        return false;
    }
    sonora::stems::HpssSeparator hpss;
    const float* ch[1] = {region.samples.data()};
    sonora::stems::StemRequest req;
    req.in = ch;
    req.channels = 1;
    req.frames = static_cast<std::int64_t>(region.samples.size());
    req.sample_rate = static_cast<int>(region.sample_rate);
    sonora::stems::StemResult res;
    std::string err;
    if (!hpss.separate(req, res, nullptr, &err)) {
        error = "tonematch-neural: case detection failed: " + err;
        return false;
    }
    const double h = energy(res.stems[static_cast<std::size_t>(StemKind::Harmonic)]);
    const double p = energy(res.stems[static_cast<std::size_t>(StemKind::Percussive)]);
    const double total = energy(region.samples);
    if (!(total > 1e-12) || !(h + p > 1e-12)) {
        error = "tonematch-neural: the reference region is silent";
        return false;
    }
    out.harmonic_ratio = h / (h + p);
    out.low_band_ratio = low_band_energy(region.samples, region.sample_rate) / total;
    return true;
}

sonora::tonematch::Mode classify(const Dominance& d) {
    const bool stem = d.harmonic_ratio >= kMinHarmonicRatio && d.low_band_ratio <= kMaxLowBandRatio;
    return stem ? sonora::tonematch::Mode::Isolated : sonora::tonematch::Mode::Mix;
}

}  // namespace sonora::analyze::neural
