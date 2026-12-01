// SPDX-License-Identifier: GPL-3.0-or-later
//
// Deterministic material for the Sync Tracks tests (ADR-0353): drum-like
// bursts, clicks, and two sustained signals with no quiet frame at all, a
// harmonic bass and a saturated guitar-like tone with noise, whose notes
// change at known onsets. Every onset time is the grid plus a known offset
// function, so the test knows the truth.
#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace sync_synth {

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;

struct Lcg {
    std::uint32_t s = 12345;
    double next() {
        s = s * 1664525u + 1013904223u;
        return double(s >> 8) / double(1u << 24) * 2.0 - 1.0;
    }
};

// Onset times (frames) of a straight grid: `per_beat` notes per beat at
// `bpm`, from `first_s`, for `seconds`, each moved by offset_ms(t).
inline std::vector<double> grid_times(double bpm, int per_beat, double first_s, double seconds,
                                      const std::function<double(double)>& offset_ms) {
    std::vector<double> t;
    const double step = 60.0 / bpm / per_beat;
    for (double s = first_s; s < seconds - 0.3; s += step) t.push_back((s + offset_ms(s) / 1000.0) * kRate);
    return t;
}

inline std::vector<float> silence(double seconds) { return std::vector<float>(std::size_t(seconds * kRate), 0.0f); }

// A noise burst with a low thump, 40 ms decay; every fourth one accented.
inline void add_drums(std::vector<float>& x, const std::vector<double>& at, std::uint32_t seed = 7) {
    Lcg g{seed};
    for (std::size_t k = 0; k < at.size(); ++k) {
        const double amp = k % 4 == 0 ? 0.8 : 0.45;
        const std::int64_t a = std::int64_t(std::llround(at[k]));
        for (std::int64_t i = 0; i < std::int64_t(0.15 * kRate); ++i) {
            const std::int64_t f = a + i;
            if (f < 0 || f >= std::int64_t(x.size())) continue;
            const double e = std::exp(-double(i) / (0.04 * kRate));
            x[std::size_t(f)] += float(amp * e * (0.6 * g.next() + 0.5 * std::sin(2.0 * kPi * 70.0 * i / kRate)));
        }
    }
}

// A 1 ms click per onset.
inline void add_clicks(std::vector<float>& x, const std::vector<double>& at) {
    for (double t : at) {
        const std::int64_t a = std::int64_t(std::llround(t));
        for (std::int64_t i = 0; i < 48; ++i)
            if (a + i >= 0 && a + i < std::int64_t(x.size()))
                x[std::size_t(a + i)] += float(0.7 * std::exp(-double(i) / 10.0) * (i % 2 ? -1.0 : 1.0));
    }
}

// Sustained, never silent: the note changes pitch at each onset with its
// phase carried on, and each new note has a short accent. `saturate`
// makes it guitar-like (tanh drive plus noise); otherwise a clean bass.
inline void add_sustained(std::vector<float>& x, const std::vector<double>& at, bool saturate, double base_hz) {
    static const double kSteps[] = {1.0, 1.25, 1.5, 1.335, 1.122, 0.89};
    Lcg g{99};
    double phase = 0.0;
    std::size_t note = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        while (note < at.size() && double(i) >= at[note]) ++note;
        const double hz = base_hz * kSteps[note % 6];
        const double since = note > 0 ? (double(i) - at[note - 1]) / kRate : 1.0;
        const double accent = 1.0 + 0.8 * std::exp(-since / 0.03);
        phase += 2.0 * kPi * hz / kRate;
        double v = std::sin(phase) + 0.5 * std::sin(2.0 * phase) + 0.25 * std::sin(3.0 * phase);
        if (saturate) v = std::tanh(2.5 * v) + 0.03 * g.next();
        x[i] += float(0.3 * accent * v);
    }
}

}  // namespace sync_synth
