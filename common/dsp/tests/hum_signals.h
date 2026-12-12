// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic signals for the hum remover's tests (ADR-0370): a guitar-like
// signal (plucked notes made of decaying partials, a short pick burst at each
// attack) and mains hum (a fundamental at 50 or 60 Hz, possibly drifting, and
// every harmonic of it below 8.5 kHz, amplitudes falling as 1/n down to a flat
// buzz floor, phases fixed at random). All seeded, identical on every
// compiler: the generator is xorshift, never std::distribution.
//
// The hum is built with one complex rotation per harmonic per sample (not one
// cos per harmonic), so a 12 s signal of 160 harmonics takes a fraction of a
// second.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace humtest {

constexpr double kPi = 3.14159265358979323846;

class Rng {
public:
    explicit Rng(std::uint64_t seed) : s_(seed * 2685821657736338717ULL + 1) {}
    double uniform() {
        s_ ^= s_ >> 12;
        s_ ^= s_ << 25;
        s_ ^= s_ >> 27;
        return ((s_ * 2685821657736338717ULL) >> 11) * (1.0 / 9007199254740992.0);
    }

private:
    std::uint64_t s_;
};

struct Spec {
    double fs = 48000.0, seconds = 12.0;
    // The mains frequency, ramped linearly from f0_start to f0_end between
    // ramp_start and ramp_start + ramp_len seconds.
    double f0_start = 60.0, f0_end = 60.0, ramp_start = 2.0, ramp_len = 8.0;
    double hum_dbfs = -30.0;       // amplitude of the fundamental
    double buzz_floor_db = -48.0;  // lowest harmonic amplitude, re the fundamental
    double guitar_dbfs = -40.0;    // peak of a note's first partial
    bool hum = true, guitar = true;
    std::uint64_t seed = 1;
};

struct Signal {
    std::vector<double> guitar, hum, phase;  // phase: the mains' own, in cycles
    std::vector<double> f0;
    std::vector<double> onsets;  // seconds, the picks
    std::size_t size() const { return phase.size(); }
    float mix(std::size_t i) const { return static_cast<float>(guitar[i] + hum[i]); }
};

inline Signal make(const Spec& sp) {
    Signal s;
    const auto n = static_cast<std::size_t>(sp.fs * sp.seconds);
    s.guitar.assign(n, 0.0);
    s.hum.assign(n, 0.0);
    s.phase.assign(n, 0.0);
    s.f0.assign(n, 0.0);
    double ph = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sp.fs;
        double u = sp.ramp_len > 0.0 ? (t - sp.ramp_start) / sp.ramp_len : 0.0;
        u = u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
        s.f0[i] = sp.f0_start + (sp.f0_end - sp.f0_start) * u;
        s.phase[i] = ph;
        ph += s.f0[i] / sp.fs;
    }
    Rng rng(sp.seed);
    // The hum's phases are drawn whether or not the hum is wanted, so the
    // guitar of a signal with hum and of the same signal without is the same.
    {
        const double lowest = std::min(sp.f0_start, sp.f0_end);
        const int count = static_cast<int>(8500.0 / lowest);
        const double a1 = std::pow(10.0, sp.hum_dbfs / 20.0), floor_a = a1 * std::pow(10.0, sp.buzz_floor_db / 20.0);
        std::vector<double> amp(count + 1), ca(count + 1), sa(count + 1);
        for (int k = 1; k <= count; ++k) {
            amp[k] = std::max(a1 / k, floor_a);
            const double th = rng.uniform() * 2.0 * kPi;
            ca[k] = amp[k] * std::cos(th);
            sa[k] = amp[k] * std::sin(th);
        }
        for (std::size_t i = 0; sp.hum && i < n; ++i) {
            const std::complex<double> e = std::polar(1.0, 2.0 * kPi * s.phase[i]);
            std::complex<double> z = e;
            const int kmax = std::min(count, static_cast<int>(0.49 * sp.fs / s.f0[i]));
            double acc = 0.0;
            for (int k = 1; k <= kmax; ++k, z *= e) acc += z.real() * ca[k] - z.imag() * sa[k];
            s.hum[i] = acc;
        }
    }
    if (sp.guitar) {
        const double notes[] = {82.41, 110.0, 123.47, 246.94, 329.63, 196.0, 146.83};
        for (double t0 = 0.3; t0 < sp.seconds - 0.5; t0 += 0.7 + 0.5 * rng.uniform()) {
            const double f = notes[static_cast<int>(rng.uniform() * 7.0) % 7];
            const double amp = std::pow(10.0, sp.guitar_dbfs / 20.0) * (0.6 + 0.4 * rng.uniform());
            const auto i0 = static_cast<std::size_t>(t0 * sp.fs);
            s.onsets.push_back(t0);
            const double tau = 0.5 + 0.8 * rng.uniform();
            for (int k = 1; k <= 14; ++k) {
                const double fk = f * k * (1.0 + 0.0003 * k * k);  // a little stiffness
                if (fk > 8000.0) break;
                const double ak = amp / std::pow(k, 1.3), th = rng.uniform() * 2.0 * kPi;
                const double tk = tau / std::sqrt(static_cast<double>(k));
                const auto end = std::min(n, i0 + static_cast<std::size_t>(3.5 * sp.fs));
                // A decaying sinusoid by one complex multiplication per sample.
                const std::complex<double> step = std::polar(std::exp(-1.0 / (tk * sp.fs)), 2.0 * kPi * fk / sp.fs);
                std::complex<double> w = std::polar(ak, th);
                for (std::size_t i = i0; i < end; ++i, w *= step) s.guitar[i] += w.imag();
            }
            // The pick: a short noise burst, 34 dB under the note.
            const auto burst = std::min(n, i0 + static_cast<std::size_t>(0.004 * sp.fs));
            for (std::size_t i = i0; i < burst; ++i) {
                const double tt = static_cast<double>(i - i0) / sp.fs;
                s.guitar[i] += amp * 0.02 * std::exp(-tt / 0.0008) * (rng.uniform() * 2.0 - 1.0);
            }
        }
    }
    return s;
}

// |c_n| of the component of v at n times the mains' own phase over
// [from, to), for n = 1..count: a lock-in on the true phase, so a drifting
// hum is measured as exactly as a steady one.
inline std::vector<double> harmonic_levels(const std::vector<double>& v, const Signal& s, std::size_t from,
                                           std::size_t to, int count) {
    std::vector<std::complex<double>> acc(count + 1, {0.0, 0.0});
    for (std::size_t i = from; i < to; ++i) {
        const std::complex<double> e = std::polar(1.0, -2.0 * kPi * s.phase[i]);
        std::complex<double> z = e;
        for (int k = 1; k <= count; ++k, z *= e) acc[k] += v[i] * z;
    }
    std::vector<double> out(count + 1, 0.0);
    for (int k = 1; k <= count; ++k) out[k] = std::abs(acc[k]) * 2.0 / static_cast<double>(to - from);
    return out;
}

}  // namespace humtest
