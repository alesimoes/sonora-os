// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/reverb_measure.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sonora::analyze {

namespace {

constexpr double kOnsetBelowPeak = 0.1;   // -20 dB
constexpr double kFitHighDb = -5.0;
constexpr double kFitLowDb = -25.0;

std::vector<double> mono_energy(const float* in, std::size_t frames, unsigned ch) {
    std::vector<double> e(frames);
    for (std::size_t i = 0; i < frames; ++i) {
        double s = 0.0;
        for (unsigned c = 0; c < ch; ++c) s += in[i * ch + c];
        s /= ch;
        e[i] = s * s;
    }
    return e;
}

}  // namespace

bool measure_reverb(const float* interleaved, std::size_t frames, unsigned channels,
                    double sample_rate, ReverbMeasurement& out, std::string& error) {
    if (interleaved == nullptr || frames < 16 || channels == 0 || !(sample_rate > 0.0)) {
        error = "the impulse response is empty";
        return false;
    }
    const std::vector<double> e = mono_energy(interleaved, frames, channels);
    std::size_t peak = 0;
    for (std::size_t i = 1; i < frames; ++i)
        if (e[i] > e[peak]) peak = i;
    if (!(e[peak] > 0.0) || !std::isfinite(e[peak])) {
        error = "the impulse response is silent";
        return false;
    }
    const double amp_peak = std::sqrt(e[peak]);
    std::size_t onset = 0;
    while (std::sqrt(e[onset]) < kOnsetBelowPeak * amp_peak) ++onset;

    // Noise floor: mean energy of the last tenth; the integral is cut where a
    // 5 ms mean first falls within 3 dB of it after the peak.
    const std::size_t tail = std::max<std::size_t>(frames / 10, 1);
    double floor_e = 0.0;
    for (std::size_t i = frames - tail; i < frames; ++i) floor_e += e[i];
    floor_e /= static_cast<double>(tail);
    // A decay is only measurable when the peak stands at least the fit range
    // plus a 5 dB margin over the floor; steady noise has a peak about 10 dB
    // over its own mean and so is refused here, not fitted to its random walk.
    if (e[peak] < floor_e * std::pow(10.0, (-kFitLowDb + 5.0) / 10.0)) {
        error = "the decay is not above the noise floor";
        return false;
    }
    const std::size_t win = std::max<std::size_t>(static_cast<std::size_t>(0.005 * sample_rate), 1);
    std::size_t cut = frames;
    for (std::size_t i = peak + win; i + win <= frames; i += win) {
        double m = 0.0;
        for (std::size_t k = i; k < i + win; ++k) m += e[k];
        if (m / static_cast<double>(win) < 2.0 * floor_e) {
            cut = i;
            break;
        }
    }
    if (cut <= onset) {
        error = "the decay is not above the noise floor";
        return false;
    }
    // Schroeder integral from the cut back to the onset, the floor taken off
    // so it does not bend the curve.
    std::vector<double> edc(cut - onset);
    double acc = 0.0;
    for (std::size_t i = cut; i-- > onset;) {
        acc += std::max(e[i] - floor_e, 0.0);
        edc[i - onset] = acc;
    }
    if (!(edc[0] > 0.0)) {
        error = "the decay is not above the noise floor";
        return false;
    }
    // Least-squares line of the decay curve (dB against seconds) in the T20 range.
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, lowest = 0.0;
    for (std::size_t i = 0; i < edc.size(); ++i) {
        if (!(edc[i] > 0.0)) break;
        const double db = 10.0 * std::log10(edc[i] / edc[0]);
        lowest = std::min(lowest, db);
        if (db > kFitHighDb || db < kFitLowDb) continue;
        const double t = static_cast<double>(i) / sample_rate;
        n += 1;
        sx += t;
        sy += db;
        sxx += t * t;
        sxy += t * db;
    }
    out.decay_range_db = -lowest;
    const double den = n * sxx - sx * sx;
    if (n < 8 || !(den > 0.0)) {
        error = "the decay does not fall 25 dB above the noise floor: no RT60";
        return false;
    }
    const double slope = (n * sxy - sx * sy) / den;   // dB per second
    if (!(slope < 0.0)) {
        error = "the response does not decay";
        return false;
    }
    out.rt60_s = -60.0 / slope;
    out.predelay_ms = 1000.0 * static_cast<double>(onset) / sample_rate;
    return true;
}

}  // namespace sonora::analyze
