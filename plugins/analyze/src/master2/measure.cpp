// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <complex>

#include "master_analyser.h"
#include "master_curve.h"
#include "sonora/analyze/master2.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/math.h"
#include "sonora/mastering2/input_check.h"
#include "spectrum.h"

namespace sonora::analyze::master2 {

namespace {

// 3 Hz bins at 48 kHz: a sixth of an octave at 40 Hz is 4.6 Hz wide.
constexpr std::uint32_t kFineFrame = 16384;
constexpr Band kWide[kWideBands] = {{20.0, 150.0}, {150.0, 1000.0}, {1000.0, 5000.0}, {5000.0, 18000.0}};

// The leveller's bands (Leveller::band_hz): 40 to 250 Hz, evenly in octaves.
double low_hz(std::uint32_t band) { return 40.0 * std::pow(250.0 / 40.0, band / double(kLowBands - 1)); }

// Mean power per bin between two frequencies, the partial bins at the edges
// weighed in, so a narrow band does not jump from one bin to the next.
double density(const std::vector<double>& p, double lo_hz, double hi_hz, double rate) {
    const double per_bin = rate / kFineFrame;
    const double lo = lo_hz / per_bin, hi = std::min(hi_hz / per_bin, double(p.size() - 1));
    double sum = 0.0, width = 0.0;
    for (auto k = static_cast<std::size_t>(std::floor(lo + 0.5)); k < p.size() && double(k) - 0.5 < hi; ++k) {
        const double w = std::min(hi, double(k) + 0.5) - std::max(lo, double(k) - 0.5);
        if (w <= 0.0) continue;
        sum += w * p[k];
        width += w;
    }
    return width > 0.0 ? sum / width : 0.0;
}

void low_end(const std::vector<double>& p, double rate, Figures& f) {
    // Level against log frequency, and the least-squares line through it.
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    for (std::uint32_t b = 0; b < kLowBands; ++b) {
        const double hz = low_hz(b), half = std::pow(2.0, 1.0 / 12.0);
        // Power in the band, not per bin: what a third-octave reading shows.
        f.low_db[b] = to_db(density(p, hz / half, hz * half, rate) * hz);
        sx += b;
        sy += f.low_db[b];
        sxx += double(b) * b;
        sxy += b * f.low_db[b];
    }
    const double n = kLowBands;
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), at0 = (sy - slope * sx) / n;
    double sum = 0.0;
    f.low_worst_db = 0.0;
    for (std::uint32_t b = 0; b < kLowBands; ++b) {
        f.low_line_db[b] = at0 + slope * b;
        const double d = f.low_db[b] - f.low_line_db[b];
        sum += d * d;
        if (std::fabs(d) > std::fabs(f.low_worst_db)) {
            f.low_worst_db = d;
            f.low_worst_hz = low_hz(b);
        }
    }
    f.low_spread_db = std::sqrt(sum / n);
}

// Narrow peaks: a twelfth of an octave over the mean of the octave round it.
void peaks(const std::vector<double>& p, double rate, Figures& f) {
    constexpr double kFrom = 150.0, kTo = 12000.0, kStep = 1.0 / 24.0;
    constexpr double kKeepDb = 2.0;
    const double top = std::min(kTo, 0.33 * rate);
    std::vector<double> hz, db;
    for (double at = kFrom / std::sqrt(2.0); at < top * std::sqrt(2.0); at *= std::pow(2.0, kStep)) {
        const double half = std::pow(2.0, 1.0 / 24.0);
        hz.push_back(at);
        db.push_back(to_db(density(p, at / half, at * half, rate)));
    }
    constexpr std::size_t kHalf = 12;  // half an octave of steps
    std::vector<m2::Resonance> found;
    for (std::size_t i = kHalf; i + kHalf < db.size(); ++i) {
        if (db[i] < db[i - 1] || db[i] < db[i + 1]) continue;
        double mean = 0.0;
        for (std::size_t k = i - kHalf; k <= i + kHalf; ++k) mean += db[k] / (2.0 * kHalf + 1.0);
        if (db[i] - mean >= kKeepDb) found.push_back({hz[i], db[i] - mean});
    }
    std::sort(found.begin(), found.end(),
              [](const m2::Resonance& a, const m2::Resonance& b) { return a.excess_db > b.excess_db; });
    for (const m2::Resonance& r : found) {
        const bool near = std::any_of(f.resonances.begin(), f.resonances.end(), [&](const m2::Resonance& q) {
            return std::fabs(std::log2(r.hz / q.hz)) < 1.0 / 3.0;
        });
        if (!near && f.resonances.size() < 8) f.resonances.push_back(r);
    }
}

// The strongest frequency of the hits that start in `band`, or 0 with fewer
// than four of them.
double hit_hz(const StereoBuffer& a, const std::vector<double>& band, const std::vector<double>& other, double lo_hz,
              double hi_hz) {
    constexpr std::uint32_t kFft = 32768;
    const auto block = static_cast<std::size_t>(std::lround(0.02 * a.sample_rate));
    const auto length = static_cast<std::size_t>(0.16 * a.sample_rate);
    const double median = percentile_db(band, 0.5);
    dsp::RealFft fft;
    if (length > kFft || !fft.prepare(kFft)) return 0.0;
    std::vector<double> x(kFft), sum(kFft / 2 + 1, 0.0);
    std::vector<std::complex<double>> bins(kFft / 2 + 1);
    int hits = 0;
    for (std::size_t b = 2; b < band.size() && hits < 64; ++b) {
        const double now = to_db(band[b]);
        if (now < median + 6.0 || now < to_db(band[b - 2]) + 6.0 || band[b] < other[b]) continue;
        const std::size_t at = b * block;
        if (at + length > a.left.size()) break;
        std::fill(x.begin(), x.end(), 0.0);
        for (std::size_t i = 0; i < length; ++i)
            x[i] = (0.5 - 0.5 * std::cos(dsp::kTwoPi * double(i) / double(length))) * (a.left[at + i] + a.right[at + i]);
        fft.forward(x.data(), bins.data());
        for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += std::norm(bins[k]);
        ++hits;
        b += 5;  // 100 ms: the same hit
    }
    if (hits < 4) return 0.0;
    const double per_bin = a.sample_rate / kFft;
    std::size_t best = 0;
    for (auto k = static_cast<std::size_t>(lo_hz / per_bin); double(k) * per_bin <= hi_hz; ++k)
        if (best == 0 || sum[k] > sum[best]) best = k;
    return double(best) * per_bin;
}

double mean_deviation(const MasterDiagnosis& d, double lo_hz, double hi_hz) {
    double sum = 0.0;
    int n = 0;
    for (int b = 0; b < kThirdOctaveBands; ++b) {
        if (!d.band_valid[b] || kThirdOctaveHz[b] < lo_hz || kThirdOctaveHz[b] > hi_hz) continue;
        sum += d.deviation_db[b];
        ++n;
    }
    return n > 0 ? sum / n : 0.0;
}

// 10th to 90th percentile of the 3 s level.
double slow_spread(const std::vector<double>& blocks) {
    constexpr std::size_t kSpan = 150;
    if (blocks.size() < 2 * kSpan) return 0.0;
    std::vector<double> slow;
    for (std::size_t at = 0; at + kSpan <= blocks.size(); at += kSpan / 3) {
        double sum = 0.0;
        for (std::size_t i = at; i < at + kSpan; ++i) sum += blocks[i];
        if (sum / kSpan > 1e-7) slow.push_back(sum / kSpan);
    }
    return slow.size() < 3 ? 0.0 : percentile_db(slow, 0.9) - percentile_db(slow, 0.1);
}

m2::InputState input_state(const StereoBuffer& a, double lufs) {
    m2::InputCheck check;
    const float* in[2] = {a.left.data(), a.right.data()};
    check.process(in, 2, static_cast<std::uint32_t>(a.left.size()));
    return check.state(lufs, double(a.left.size()) / a.sample_rate);
}

}  // namespace

bool measure(const StereoBuffer& a, Figures& out, std::string& error) {
    master::MasterAnalyser analyser;
    MasterDiagnosis d;
    if (!analyser.measure(a, master::sonora_curve(), d, error)) return false;
    master::ExtraMeasures extra;
    if (!master::measure_extras(a, extra, error)) return false;
    std::vector<double> spectrum;
    if (!mean_spectrum(a, kFineFrame, spectrum)) {
        error = "the audio is too short or too quiet to measure";
        return false;
    }

    Figures f;
    f.seconds = double(a.left.size()) / a.sample_rate;
    f.integrated_lufs = d.integrated_lufs;
    f.true_peak_dbtp = d.true_peak_dbtp;
    f.loudness_range_lu = d.loudness_range_lu;
    f.correlation = d.correlation;
    f.peak_to_loudness = d.true_peak_dbtp - d.integrated_lufs;
    f.low_side_db = d.low_side_db;
    f.sub_db = extra.sub_db;
    f.input = input_state(a, d.integrated_lufs);
    low_end(spectrum, a.sample_rate, f);
    peaks(spectrum, a.sample_rate, f);

    const std::vector<double> bottom = band_blocks(a, {40.0, 85.0}), toms = band_blocks(a, {85.0, 170.0});
    const std::vector<double> low = band_blocks(a, {40.0, 100.0}), upper = band_blocks(a, {100.0, 250.0});
    f.hit_db = percentile_db(low, 0.99) - percentile_db(low, 0.5);
    double low_sum = 0.0, upper_sum = 0.0;
    for (std::size_t i = 0; i < low.size(); ++i) low_sum += low[i], upper_sum += upper[i];
    f.upper_low_db = to_db(upper_sum) - to_db(low_sum);
    f.kick_hz = hit_hz(a, bottom, toms, 40.0, 85.0);
    f.tom_hz = hit_hz(a, toms, bottom, 85.0, 170.0);
    f.level_p90_db = percentile_db(level_blocks(a), 0.9);
    for (std::uint32_t b = 0; b < kWideBands; ++b) {
        const std::vector<double> blocks = band_blocks(a, kWide[b]);
        f.band_p90_db[b] = percentile_db(blocks, 0.9);
        f.band_spread_db[b] = slow_spread(blocks);
    }

    f.tone_low_db = mean_deviation(d, 60.0, 250.0);
    f.tone_mud_db = mean_deviation(d, 250.0, 500.0);
    f.tone_mid_db = mean_deviation(d, 2000.0, 5000.0);
    f.tone_air_db = mean_deviation(d, 8000.0, 16000.0);
    for (int b = 0; b < kThirdOctaveBands; ++b) {
        if (!d.band_valid[b] || d.mono_loss_db[b] <= f.worst_mono_loss_db) continue;
        f.worst_mono_loss_db = d.mono_loss_db[b];
        f.worst_mono_hz = kThirdOctaveHz[b];
    }
    for (const m2::Resonance& r : f.resonances) {
        if (r.hz < 2000.0) continue;
        f.harsh_p90_db = percentile_db(band_blocks(a, {r.hz / 1.4, r.hz * 1.4}), 0.9);
        break;
    }
    out = std::move(f);
    return true;
}

}  // namespace sonora::analyze::master2
