// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic mixes for the Master Assistant tests (ADR-0318, plan §7): free,
// seeded, with a known spectral imbalance, stereo image and loudness. Each is
// a sum of two sinusoids per third-octave band with random phases (so the
// band powers are the ones asked for), a mild periodic amplitude envelope for
// crest, and a side component per partial. No recording, no sample, nothing
// third-party.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "master_analyser.h"
#include "master_curve.h"

namespace sonora::analyze::mtest {

inline int& failures() {
    static int n = 0;
    return n;
}

inline void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++failures();
    }
}

inline bool quick() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

// xorshift64*: the same bytes on every compiler.
class Rng {
public:
    explicit Rng(std::uint64_t seed) : s_(seed ? seed : 0x9e3779b97f4a7c15ull) {}
    double uniform() {  // [0, 1)
        s_ ^= s_ >> 12, s_ ^= s_ << 25, s_ ^= s_ >> 27;
        return double((s_ * 0x2545f4914f6cdd1dull) >> 11) / 9007199254740992.0;
    }

private:
    std::uint64_t s_;
};

constexpr double kRate = 48000.0;

struct MixSpec {
    double seconds = 10.0;
    double lufs = -18.0;         // integrated, set after building
    // Imbalance added to the curve, dB per band (re the balanced mix).
    double bump_db = 0.0, bump_hz = 250.0, bump_octaves = 0.45;  // a gaussian bell
    double shelf_db = 0.0, shelf_hz = 6000.0;                    // a step above shelf_hz
    double side = 0.1;           // side/mid amplitude ratio of every partial
    double sub_side = -1.0;      // side/mid below 120 Hz when >= 0
    double punch = 0.3;          // depth of the 2 Hz amplitude envelope (crest)
    double decay_s = 0.1;
    double quiet_intro_s = 0.0;  // the first seconds, 20 dB down
    double quiet_db = -20.0;
    double crush = 0.0;          // > 0: tanh drive of a peak-normalised mix (a crushed master)
    std::uint64_t seed = 1;
};

inline double imbalance_db(const MixSpec& m, double hz) {
    double d = 0.0;
    if (m.bump_db != 0.0) {
        const double x = std::log2(hz / m.bump_hz) / m.bump_octaves;
        d += m.bump_db * std::exp(-0.5 * x * x);
    }
    if (m.shelf_db != 0.0) d += m.shelf_db / (1.0 + std::exp(-6.0 * std::log2(hz / m.shelf_hz)));
    return d;
}

inline void scale(StereoBuffer& b, double g) {
    for (float& x : b.left) x = static_cast<float>(x * g);
    for (float& x : b.right) x = static_cast<float>(x * g);
}

inline double lufs_of(const StereoBuffer& b) {
    master::MasterAnalyser a;
    MasterDiagnosis d;
    std::string err;
    if (!a.measure(b, master::sonora_curve(), d, err)) return -200.0;
    return d.integrated_lufs;
}

inline StereoBuffer make_mix(const MixSpec& m) {
    const SpectralTarget curve = master::sonora_curve();
    const std::size_t n = static_cast<std::size_t>(m.seconds * kRate);
    StereoBuffer b;
    b.sample_rate = kRate;
    b.left.assign(n, 0.0f);
    b.right.assign(n, 0.0f);
    Rng rng(m.seed);
    std::vector<double> l(n, 0.0), r(n, 0.0);
    for (int band = 0; band < kThirdOctaveBands; ++band) {
        const double fc = 1000.0 * std::pow(2.0, (band - 14) / 3.0);
        for (int k = 0; k < 2; ++k) {
            const double f = fc * std::pow(2.0, k == 0 ? -1.0 / 12.0 : 1.0 / 12.0);
            const double a = std::pow(10.0, (curve.band_db[band] + imbalance_db(m, fc)) / 20.0);
            const double side = (m.sub_side >= 0.0 && f < 120.0) ? m.sub_side : m.side;
            const std::complex<double> step = std::polar(1.0, 2.0 * 3.14159265358979323846 * f / kRate);
            std::complex<double> zm = std::polar(1.0, 6.283185307179586 * rng.uniform());
            std::complex<double> zs = std::polar(1.0, 6.283185307179586 * rng.uniform());
            for (std::size_t i = 0; i < n; ++i) {
                const double mid = a * zm.real(), sd = side * a * zs.real();
                l[i] += mid + sd;
                r[i] += mid - sd;
                zm *= step;
                zs *= step;
                if ((i & 0xfff) == 0xfff) {  // the recurrence drifts in the last bits
                    zm /= std::abs(zm);
                    zs /= std::abs(zs);
                }
            }
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        const double t = double(i) / kRate;
        const double env = (1.0 - m.punch) + m.punch * std::exp(-std::fmod(t, 0.5) / m.decay_s);
        const double sec = t < m.quiet_intro_s ? std::pow(10.0, m.quiet_db / 20.0) : 1.0;
        b.left[i] = static_cast<float>(l[i] * env * sec);
        b.right[i] = static_cast<float>(r[i] * env * sec);
    }
    if (m.crush > 0.0) {
        double peak = 0.0;
        for (std::size_t i = 0; i < n; ++i) peak = std::max({peak, double(std::fabs(b.left[i])), double(std::fabs(b.right[i]))});
        const double k = m.crush;
        for (std::size_t i = 0; i < n; ++i) {
            b.left[i] = static_cast<float>(std::tanh(k * b.left[i] / peak) / std::tanh(k));
            b.right[i] = static_cast<float>(std::tanh(k * b.right[i] / peak) / std::tanh(k));
        }
    }
    const double now = lufs_of(b);
    scale(b, std::pow(10.0, (m.lufs - now) / 20.0));
    return b;
}

}  // namespace sonora::analyze::mtest
