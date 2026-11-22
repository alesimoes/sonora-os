// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>

#include "reference_prep.h"
#include "tone_spectral.h"
#include "sonora/stems/separators.h"

namespace sonora::analyze::neural {
namespace {

// Calibrated on the suite's synthetic stems and mixes (tests/test_tonematch_neural_prep.cpp
// prints the figures): stems measure sustained 0.80-0.96 and a low band of
// 0.001-0.003, mixes with a bass a low band of 0.21-0.26 (the sustained
// share does not separate them: a bass is sustained too). The bar is a
// heuristic by design.
constexpr double kMinHarmonicRatio = 0.80;
constexpr double kMaxLowBandRatio = 0.02;

double energy(const std::vector<float>& x) {
    double s = 0.0;
    for (float v : x) s += double(v) * double(v);
    return s;
}

// The share of the long-term power below kGuitarFloorHz. Read from Welch's
// spectrum (1.46 Hz bins), not a filter: four one-poles at 50 Hz, the first
// design, put a 55 Hz bass only 9 dB further down than the guitar's 82 Hz
// string, and a bass-and-kick bed measured 0.014, under the bar (the prep
// test). A bin is either below the guitar's range or not.
constexpr double kGuitarFloorHz = 70.0;  // under drop D's 73.4 Hz string
// Below 20 Hz is offset and drift, not a bass: a chain's DC offset (the
// repository's test networks carry one) must not make a stem a Mix.
constexpr double kInfrasonicHz = 20.0;

double low_band_ratio(const std::vector<float>& x, double rate) {
    const tonematch::LongTermSpectrum s = tonematch::long_term_spectrum(x, rate);
    if (!s.valid) return 0.0;
    double low = 0.0, all = 0.0;
    for (std::size_t i = 1; i < s.power.size(); ++i) {
        const double f = double(i) * s.bin_hz;
        if (f < kInfrasonicHz) continue;
        all += s.power[i];
        if (f < kGuitarFloorHz) low += s.power[i];
    }
    return all > 0.0 ? low / all : 0.0;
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
    out.low_band_ratio = low_band_ratio(region.samples, region.sample_rate);
    return true;
}

sonora::tonematch::Mode classify(const Dominance& d) {
    const bool stem = d.harmonic_ratio >= kMinHarmonicRatio && d.low_band_ratio <= kMaxLowBandRatio;
    return stem ? sonora::tonematch::Mode::Isolated : sonora::tonematch::Mode::Mix;
}

}  // namespace sonora::analyze::neural
