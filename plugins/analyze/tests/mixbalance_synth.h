// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic mixes for the Mix Balance tests (ADR-0315, plan §7): seeded,
// free, nothing recorded. A "track" is band-limited noise built in the
// frequency domain (random phase, a power-law spectrum inside each part), so
// its band energies are known by construction and stationary; a slow level
// step pattern gives a band a known dynamic range; parts at different gains
// give a known spectral imbalance. The four sources of the standard mix lie
// in separate frequency ranges, so a balanced mix has nothing contested and
// every imbalance a test adds is the only one.
#pragma once

#include <cmath>
#include <complex>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_search.h"
#include "sonora/dsp/fft.h"
#include "tonematch_synth.h"

namespace sonora::analyze::test {

constexpr double kMixSeconds = 10.0;

struct Part {
    double lo_hz, hi_hz;
    double gain_db = 0.0;
};

// Noise whose spectrum is flat inside `parts` (power density ~ 1/f^`tilt`/3 dB
// per octave aside), RMS `rms` when every part's gain is 0; gains then change
// the level of their part against the others. Periodic with 2.7 s.
inline MonoBuffer part_noise(const std::vector<Part>& parts, double rms, double seconds, std::uint64_t seed,
                             double tilt_db_oct = 0.0) {
    constexpr std::uint32_t n = 131072;
    const double rate = kSynthRate;
    sonora::dsp::RealFft fft;
    fft.prepare(n);
    Rng rng(seed);
    std::vector<double> phase(n / 2 + 1);
    for (double& p : phase) p = 3.14159265358979 * rng.uniform();
    const double alpha = tilt_db_oct / 3.0103;
    auto synth = [&](bool with_gain) {
        std::vector<std::complex<double>> X(n / 2 + 1);
        for (std::uint32_t k = 1; k < n / 2; ++k) {
            const double f = double(k) * rate / n;
            for (const Part& p : parts)
                if (f >= p.lo_hz && f < p.hi_hz) {
                    const double g = with_gain ? std::pow(10.0, p.gain_db / 20.0) : 1.0;
                    X[k] = std::polar(g * std::pow(f, -alpha / 2.0), phase[k]);
                }
        }
        std::vector<double> x(n);
        fft.inverse(X.data(), x.data());
        return x;
    };
    const std::vector<double> nominal = synth(false), shaped = synth(true);
    double ms = 0.0;
    for (double v : nominal) ms += v * v;
    const double scale = rms / std::sqrt(ms / double(n));
    MonoBuffer out;
    out.sample_rate = rate;
    out.samples.resize(static_cast<std::size_t>(seconds * rate));
    for (std::size_t i = 0; i < out.samples.size(); ++i) out.samples[i] = static_cast<float>(scale * shaped[i % n]);
    return out;
}

// Steady sines (random phase): a harmonic instrument whose band levels do not
// fluctuate from frame to frame, which noise's do. The masking tests use them:
// a contested band then has one gap, not a spread of them.
inline MonoBuffer sine_comb(const std::vector<double>& freqs, double amp, double seconds, std::uint64_t seed) {
    Rng rng(seed);
    MonoBuffer out;
    out.sample_rate = kSynthRate;
    out.samples.assign(static_cast<std::size_t>(seconds * kSynthRate), 0.0f);
    for (double f : freqs) {
        const double phase = 3.14159265358979 * rng.uniform();
        for (std::size_t i = 0; i < out.samples.size(); ++i)
            out.samples[i] += static_cast<float>(amp * std::sin(2.0 * 3.14159265358979 * f * double(i) / kSynthRate + phase));
    }
    return out;
}

// Alternating `depth_db` steps every `half_period_s` (smoothed over 60 ms):
// a band whose 400 ms level swings by about `depth_db`.
inline void modulate(MonoBuffer& b, double depth_db, double half_period_s) {
    const double rate = b.sample_rate, ramp = 0.06 * rate;
    const double half = half_period_s * rate;
    for (std::size_t i = 0; i < b.samples.size(); ++i) {
        const double pos = std::fmod(double(i), 2.0 * half);
        double low;  // 0 = full level, 1 = depth_db down
        if (pos < half) low = 0.0;
        else if (pos < half + ramp) low = (pos - half) / ramp;
        else if (pos < 2.0 * half - ramp) low = 1.0;
        else low = (2.0 * half - pos) / ramp;
        b.samples[i] *= static_cast<float>(std::pow(10.0, -depth_db * low / 20.0));
    }
}

// The standard four sources, disjoint in frequency (gaps of two or more ERB
// bands between them), at levels that make a plausible tilt. `gain_db[i]`
// scales source i for a test's imbalance (bass, pad, lead, hats).
struct Sources {
    double bass_db = 0, pad_db = 0, lead_db = 0, hats_db = 0;
    double pad_low_db = 0;   // the pad's 200-400 Hz part alone
    double lead_depth_db = 0; // level swing of the lead
    double lead_lo = 800.0, lead_hi = 5000.0;
};

inline std::vector<MixTrackInput> standard_tracks(const Sources& s, double seconds = kMixSeconds) {
    auto db = [](double d) { return std::pow(10.0, d / 20.0); };
    std::vector<MixTrackInput> t(4);
    t[0].track_id = "bass";
    t[0].audio = part_noise({{40, 120}}, 0.10 * db(s.bass_db), seconds, 11);
    t[1].track_id = "pad";
    t[1].audio = part_noise({{200, 400, s.pad_low_db}, {400, 600}}, 0.08 * db(s.pad_db), seconds, 12);
    t[2].track_id = "lead";
    t[2].audio = part_noise({{s.lead_lo, s.lead_hi}}, 0.06 * db(s.lead_db), seconds, 13);
    if (s.lead_depth_db > 0.0) modulate(t[2].audio, s.lead_depth_db, 1.0);
    t[3].track_id = "hats";
    t[3].audio = part_noise({{7000, 16000}}, 0.03 * db(s.hats_db), seconds, 14);
    return t;
}

inline MonoBuffer sum_tracks(const std::vector<MixTrackInput>& t) {
    MonoBuffer s;
    s.sample_rate = kSynthRate;
    s.samples.assign(t.front().audio.samples.size(), 0.0f);
    for (const auto& x : t)
        for (std::size_t i = 0; i < s.samples.size(); ++i) s.samples[i] += x.audio.samples[i];
    return s;
}

}  // namespace sonora::analyze::test
