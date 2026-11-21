// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>

#include "tone_audio.h"
#include "tone_notes.h"

namespace sonora::analyze::tonematch {
namespace {

constexpr double kFrameS = 0.010;
constexpr double kActiveRelDb = -40.0;  // frames under this against the loudest are silence
constexpr double kOnsetRiseDb = 6.0;
constexpr std::size_t kOnsetLookback = 4;   // frames
constexpr std::size_t kRefractory = 15;     // 150 ms
constexpr std::size_t kPeakSearch = 8;      // 80 ms
constexpr std::size_t kSustainFrom = 20, kSustainTo = 40;  // 200-400 ms after the peak
constexpr std::size_t kMaxDecay = 300;      // 3 s

double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

struct Onset {
    std::size_t peak = 0;
    std::size_t next = 0;  // the next onset, or the envelope's end
};

std::vector<Onset> find_onsets(const std::vector<double>& env_db, double loudest_db) {
    std::vector<std::size_t> starts;
    std::size_t last = 0;
    bool any = false;
    for (std::size_t i = kOnsetLookback; i < env_db.size(); ++i) {
        if (env_db[i] < loudest_db + kActiveRelDb + 5.0) continue;
        double floor_db = env_db[i - 1];
        for (std::size_t j = 2; j <= kOnsetLookback; ++j) floor_db = std::min(floor_db, env_db[i - j]);
        if (env_db[i] - floor_db >= kOnsetRiseDb && (!any || i - last >= kRefractory)) {
            starts.push_back(i);
            last = i;
            any = true;
        }
    }
    std::vector<Onset> out;
    for (std::size_t k = 0; k < starts.size(); ++k) {
        Onset o;
        const std::size_t end = std::min(starts[k] + kPeakSearch, env_db.size() - 1);
        o.peak = starts[k];
        for (std::size_t i = starts[k]; i <= end; ++i)
            if (env_db[i] > env_db[o.peak]) o.peak = i;
        o.next = k + 1 < starts.size() ? starts[k + 1] : env_db.size();
        out.push_back(o);
    }
    return out;
}

// Frame position, fractional, where the amplitude first falls to `level`.
bool crossing(const std::vector<double>& amp, std::size_t from, std::size_t to, double level, double& pos) {
    for (std::size_t t = from + 1; t < to; ++t)
        if (amp[t] <= level) {
            const double a = amp[t - 1], b = amp[t];
            pos = double(t - 1) + (a > b ? (a - level) / (a - b) : 0.0);
            return true;
        }
    return false;
}

}  // namespace

void fill_dynamics(const std::vector<float>& x, double rate, FeatureValue& crest, FeatureValue& onset_sustain,
                   FeatureValue& decay_ms) {
    crest.valid = onset_sustain.valid = decay_ms.valid = false;
    const std::size_t frame = static_cast<std::size_t>(kFrameS * rate);
    const std::size_t n = x.size() / frame;
    if (n < 10) return;
    std::vector<double> amp(n), env_db(n);
    double loudest = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        amp[i] = std::sqrt(mean_square(x, i * frame, (i + 1) * frame));
        env_db[i] = power_db(amp[i] * amp[i]);
        loudest = std::max(loudest, env_db[i]);
    }
    if (!(amp[0] >= 0.0) || loudest < -150.0) return;

    double peak = 0.0, ms = 0.0;
    std::size_t active = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (env_db[i] < loudest + kActiveRelDb) continue;
        for (std::size_t k = i * frame; k < (i + 1) * frame; ++k) peak = std::max(peak, std::fabs(double(x[k])));
        ms += amp[i] * amp[i];
        ++active;
    }
    if (active >= 10 && ms > 0.0) {
        crest.values[0] = 20.0 * std::log10(peak / std::sqrt(ms / double(active)));
        crest.valid = true;
    }

    std::vector<double> sustain, decay;
    for (const Onset& o : find_onsets(env_db, loudest)) {
        if (o.peak + kSustainTo < o.next) {
            double m = 0.0;
            for (std::size_t i = o.peak + kSustainFrom; i < o.peak + kSustainTo; ++i) m += env_db[i];
            sustain.push_back(env_db[o.peak] - m / double(kSustainTo - kSustainFrom));
        }
        const std::size_t to = std::min(o.next, std::min(o.peak + kMaxDecay, n));
        double t90 = 0.0, t10 = 0.0;
        if (crossing(amp, o.peak, to, 0.9 * amp[o.peak], t90) && crossing(amp, o.peak, to, 0.1 * amp[o.peak], t10) &&
            t10 > t90)
            decay.push_back((t10 - t90) * kFrameS * 1000.0);
    }
    if (sustain.size() >= 2) {
        onset_sustain.values[0] = median(sustain);
        onset_sustain.valid = true;
    }
    if (decay.size() >= 2) {
        decay_ms.values[0] = median(decay);
        decay_ms.valid = true;
    }
}

}  // namespace sonora::analyze::tonematch
