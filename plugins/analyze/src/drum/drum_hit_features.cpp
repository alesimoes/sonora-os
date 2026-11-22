// SPDX-License-Identifier: GPL-3.0-or-later
#include "drum_hit_features.h"

#include <algorithm>
#include <cmath>

#include "drum_dsp.h"
#include "sonora/analyze/drum_features.h"
#include "sonora/analyze/hit_features.h"

namespace sonora::analyze::drum {
namespace {

constexpr std::size_t kEarlyLen = 4096;   // 85 ms
constexpr std::size_t kEarlyFft = 16384;  // 2.9 Hz bins
constexpr std::size_t kFullFft = 32768;   // 1.5 Hz bins: the sub bands are 1.7 Hz wide

void put(FeatureSet& s, const char* family, const char* id, double v, std::size_t i = 0) {
    for (auto& f : s.families)
        if (f.family == family)
            for (auto& x : f.values)
                if (x.id == id) {
                    x.values[i] = v;
                    x.valid = true;
                }
}

bool has(const FeatureSet& s, const char* family) {
    for (const auto& f : s.families)
        if (f.family == family) return true;
    return false;
}

double rms(const std::vector<float>& x, std::size_t a, std::size_t b) {
    b = std::min(b, x.size());
    if (a >= b) return 0.0;
    double s = 0.0;
    for (std::size_t i = a; i < b; ++i) s += double(x[i]) * double(x[i]);
    return std::sqrt(s / double(b - a));
}

void measure_attack(const std::vector<float>& x, std::size_t start, std::size_t onset, FeatureSet& out) {
    const std::size_t end = std::min(x.size(), onset + std::size_t(0.030 * kRate));
    double pk = 0.0;
    for (std::size_t i = onset; i < end; ++i) pk = std::max(pk, double(std::fabs(x[i])));
    if (!(pk > 1e-9)) return;
    // A trailing 0.5 ms running maximum: the rectified wave of a 60 Hz body
    // has no rise of its own to read.
    const std::size_t hold = std::size_t(0.0005 * kRate);
    std::size_t t10 = 0, t90 = 0;
    bool got10 = false, got90 = false;
    for (std::size_t i = start; i < end && !got90; ++i) {
        double m = 0.0;
        for (std::size_t j = i + 1 > hold ? i + 1 - hold : 0; j <= i; ++j) m = std::max(m, double(std::fabs(x[j])));
        if (!got10 && m >= 0.1 * pk) t10 = i, got10 = true;
        if (m >= 0.9 * pk) t90 = i, got90 = true;
    }
    if (!got10 || !got90) return;
    put(out, "attack", "rise_ms", double(t90 - t10) * 1000.0 / kRate);
    const double r50 = rms(x, onset, onset + std::size_t(0.050 * kRate));
    if (r50 > 1e-12) put(out, "attack", "prominence_db", 20.0 * std::log10(pk / r50));
}

double peak_in(const std::vector<double>& p, std::size_t fft, double lo, double hi, std::size_t* at = nullptr) {
    const double bin = kRate / double(fft);
    double best = 0.0;
    std::size_t bi = 0;
    for (std::size_t k = std::size_t(std::ceil(lo / bin)); k < p.size() && double(k) * bin < hi; ++k)
        if (p[k] > best) best = p[k], bi = k;
    if (at) *at = bi;
    return best;
}

// Parabolic interpolation of the spectral peak in dB (J. O. Smith, Spectral
// Audio Signal Processing, "Quadratic interpolation of spectral peaks").
double refine_peak_hz(const std::vector<double>& p, std::size_t k, std::size_t fft) {
    if (k == 0 || k + 1 >= p.size()) return double(k) * kRate / double(fft);
    const double a = db10(p[k - 1]), b = db10(p[k]), c = db10(p[k + 1]);
    const double den = a - 2.0 * b + c;
    const double d = std::fabs(den) < 1e-12 ? 0.0 : 0.5 * (a - c) / den;
    return (double(k) + d) * kRate / double(fft);
}

void measure_body(const std::vector<double>& early, double total, InstrumentClass cls, FeatureSet& out, double& f0) {
    const double lo = cls == InstrumentClass::Snare ? 150.0 : 40.0, hi = cls == InstrumentClass::Snare ? 300.0 : 120.0;
    std::size_t k = 0;
    if (!(peak_in(early, kEarlyFft, lo, hi, &k) > 0.0)) return;
    f0 = refine_peak_hz(early, k, kEarlyFft);
    put(out, "body", "f0_hz", f0);
    put(out, "body", "level_db", db10(band_power(early, kEarlyFft, kRate, f0 * 0.75, f0 * 1.33)) - db10(total));
}

void measure_click_wires(const std::vector<double>& early, double total, InstrumentClass cls, FeatureSet& out) {
    const double lo = 2000.0, hi = cls == InstrumentClass::Snare ? 10000.0 : 6000.0;
    put(out, "click_wires", "level_db", db10(band_power(early, kEarlyFft, kRate, lo, hi)) - db10(total));
    const double bin = kRate / double(kEarlyFft);
    double lsum = 0.0, sum = 0.0;
    std::size_t n = 0;
    for (std::size_t k = std::size_t(lo / bin); k < early.size() && double(k) * bin < hi; ++k, ++n) {
        lsum += std::log(std::max(early[k], 1e-30));
        sum += early[k];
    }
    if (n > 0 && sum > 1e-20) put(out, "click_wires", "flatness", std::exp(lsum / double(n)) / (sum / double(n)));
}

void measure_decay(const std::vector<float>& x, std::size_t onset, InstrumentClass cls, FeatureSet& out) {
    const std::size_t frame = std::size_t((cls == InstrumentClass::Kick ? 0.024 : 0.008) * kRate);
    const std::size_t hop = std::size_t(0.002 * kRate);
    const std::size_t horizon = std::size_t(hit_window_ms(cls) * 1e-3 * kRate);
    std::vector<double> env;
    for (std::size_t i = onset; i + frame <= x.size() && i < onset + horizon; i += hop)
        env.push_back(db10(rms(x, i, i + frame) * rms(x, i, i + frame)));
    if (env.size() < 8) return;
    std::size_t pk = 0;
    for (std::size_t j = 0; j < env.size() && j * hop < std::size_t(0.030 * kRate); ++j)
        if (env[j] > env[pk]) pk = j;
    for (std::size_t j = pk + 1; j < env.size(); ++j)
        if (env[j] <= env[pk] - 20.0) {
            put(out, "decay", "t20_ms", double(j - pk) * double(hop) * 1000.0 / kRate);
            return;
        }
}

void measure_saturation(const std::vector<float>& x, std::size_t onset, InstrumentClass cls, double pk,
                        const std::vector<double>& early, double f0, bool have_f0, FeatureSet& out) {
    const std::size_t w = std::size_t(hit_window_ms(cls) * 1e-3 * kRate);
    const double rw = rms(x, onset, onset + w);
    if (rw > 1e-12 && pk > 0.0) put(out, "saturation", "crest_db", 20.0 * std::log10(pk / rw));
    if (!have_f0 || 3.0 * f0 * 1.08 > 8000.0) return;
    const double h1 = peak_in(early, kEarlyFft, f0 * 0.92, f0 * 1.08);
    const double h2 = peak_in(early, kEarlyFft, 2.0 * f0 * 0.92, 2.0 * f0 * 1.08);
    const double h3 = peak_in(early, kEarlyFft, 3.0 * f0 * 0.92, 3.0 * f0 * 1.08);
    put(out, "saturation", "h2_h3_db", db10(h2) - db10(h1), 0);
    put(out, "saturation", "h2_h3_db", db10(h3) - db10(h1), 1);
}

}  // namespace

FeatureSet measure_hit(const std::vector<float>& x, std::size_t onset, InstrumentClass cls) {
    FeatureSet out = make_feature_set(drum_families(cls));
    const std::size_t w = std::size_t(hit_window_ms(cls) * 1e-3 * kRate);
    // A hit cut off by the end of the file loses its decay: not measured.
    if (onset + w / 2 > x.size() || onset == 0) return out;
    const std::size_t pre = std::size_t(kPreMs * 1e-3 * kRate);
    const std::size_t start = onset > pre ? onset - pre : 0;

    double pk = 0.0;
    for (std::size_t i = onset; i < std::min(x.size(), onset + std::size_t(0.030 * kRate)); ++i)
        pk = std::max(pk, double(std::fabs(x[i])));
    measure_attack(x, start, onset, out);

    const auto early = hit_power_spectrum(x, onset, kEarlyLen, 10.0, kEarlyFft, kRate);
    const auto full = hit_power_spectrum(x, onset, w, 20.0, kFullFft, kRate);
    const double total = band_power(early, kEarlyFft, kRate, 20.0, 20000.0);
    if (!(total > 1e-20)) return make_feature_set(drum_families(cls));

    double f0 = 0.0;
    measure_body(early, total, cls, out, f0);
    const FeatureValue* f0v = out.find("body", "f0_hz");
    const bool have_f0 = f0v && f0v->valid;
    if (has(out, "sub")) {
        const double tf = band_power(full, kFullFft, kRate, 20.0, 20000.0);
        put(out, "sub", "level_db", db10(band_power(full, kFullFft, kRate, 30.0, 60.0)) - db10(tf));
    }
    measure_click_wires(early, total, cls, out);
    if (has(out, "ring") && onset + std::size_t(0.080 * kRate) + kEarlyLen <= x.size()) {
        const auto late = hit_power_spectrum(x, onset + std::size_t(0.080 * kRate), kEarlyLen, 40.0, kEarlyFft, kRate);
        put(out, "ring", "level_db", db10(peak_in(late, kEarlyFft, 200.0, 1000.0)) - db10(total));
    }
    measure_decay(x, onset, cls, out);
    {
        const auto bands = fine_bands_db(full, kFullFft, kRate, kHitLowHz, kHitBands);
        for (std::size_t i = 0; i < bands.size(); ++i) put(out, "hit_spectrum", "fine_db", bands[i], i);
    }
    measure_saturation(x, onset, cls, pk, early, f0, have_f0, out);
    return out;
}

FeatureSet average_hits(const std::vector<FeatureSet>& sets, InstrumentClass cls) {
    FeatureSet out = make_feature_set(drum_families(cls));
    for (auto& fam : out.families)
        for (auto& v : fam.values) {
            std::size_t valid = 0;
            std::vector<double> acc(v.values.size(), 0.0);
            for (const auto& s : sets) {
                const FeatureValue* sv = s.find(fam.family, v.id);
                if (!sv || !sv->valid) continue;
                ++valid;
                for (std::size_t i = 0; i < acc.size(); ++i) acc[i] += sv->values[i];
            }
            if (valid * 2 <= sets.size()) continue;
            for (std::size_t i = 0; i < acc.size(); ++i) v.values[i] = acc[i] / double(valid);
            v.valid = true;
        }
    return out;
}

FeatureSet measure_hits(const std::vector<float>& x, const std::vector<std::size_t>& onsets, InstrumentClass cls) {
    std::vector<FeatureSet> sets;
    for (std::size_t o : onsets) sets.push_back(measure_hit(x, o, cls));
    return average_hits(sets, cls);
}

}  // namespace sonora::analyze::drum
