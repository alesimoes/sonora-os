// SPDX-License-Identifier: GPL-3.0-or-later
//
// Synthetic drums and backing for the kit extractor's tests (no recording of
// anybody's): a kick with a click and a falling body, a snare with two modes
// and noise wires, a hat, a bass line and held guitar-like chords. A
// hand-rolled generator, so every compiler sees the same signals.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "kit_audio.h"

namespace drum_hits_synth {

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;

struct Noise {
    std::uint32_t s = 0x12345678u;
    double operator()() {
        s = s * 1664525u + 1013904223u;
        return static_cast<double>(s >> 8) / 8388608.0 - 1.0;
    }
};

inline std::size_t at_s(double seconds) { return static_cast<std::size_t>(std::llround(seconds * kRate)); }

inline void add_kick(std::vector<float>& x, std::size_t at, double level = 0.7) {
    for (std::size_t i = 0; i < at_s(0.3) && at + i < x.size(); ++i) {
        const double t = double(i) / kRate, attack = std::min(1.0, double(i) / 24.0);
        const double phase = 2.0 * kPi * (55.0 * t + 60.0 * 0.01 * (1.0 - std::exp(-t / 0.01)));
        x[at + i] += static_cast<float>(level * attack *
                                        (std::sin(phase) * std::exp(-t / 0.05) +
                                         0.5 * std::sin(2.0 * kPi * 2500.0 * t) * std::exp(-t / 0.0015)));
    }
}

inline void add_snare(std::vector<float>& x, std::size_t at, double level = 0.5, std::uint32_t seed = 7) {
    Noise n{seed};
    for (std::size_t i = 0; i < at_s(0.3) && at + i < x.size(); ++i) {
        const double t = double(i) / kRate, attack = std::min(1.0, double(i) / 24.0);
        x[at + i] += static_cast<float>(level * attack *
                                        (0.7 * std::sin(2.0 * kPi * 190.0 * t) * std::exp(-t / 0.04) +
                                         0.3 * std::sin(2.0 * kPi * 330.0 * t) * std::exp(-t / 0.03) +
                                         0.6 * n() * std::exp(-t / 0.05)));
    }
}

inline void add_hat(std::vector<float>& x, std::size_t at, double level = 0.12, std::uint32_t seed = 99) {
    Noise n{seed};
    double last = 0.0;
    for (std::size_t i = 0; i < at_s(0.06) && at + i < x.size(); ++i) {
        const double v = n();
        x[at + i] += static_cast<float>(level * 0.5 * (v - last) * std::exp(-double(i) / kRate / 0.012));
        last = v;
    }
}

// Bass roots changing each half second, and a held chord with harmonics.
inline void add_backing(std::vector<float>& x, double level) {
    const double roots[4] = {41.2, 55.0, 49.0, 36.7};
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / kRate;
        const double bass = std::sin(2.0 * kPi * roots[static_cast<int>(t * 2.0) % 4] * t);
        double chord = 0.0;
        for (const double f : {220.0, 277.2, 329.6})
            for (int h = 1; h <= 6; ++h) chord += std::sin(2.0 * kPi * f * h * t) / h;
        x[i] += static_cast<float>(level * (0.6 * bass + 0.12 * chord));
    }
}

inline std::string temp_dir(const char* name) {
    const auto p = std::filesystem::temp_directory_path() / (std::string("sonora_drumkit_") + name);
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p);
    return p.string();
}

inline std::string write_song(const std::string& dir, const char* name, const std::vector<float>& x) {
    const std::string path = (std::filesystem::path(dir) / name).string();
    std::string error;
    if (!sonora::analyze::drumkit_extract::write_audio(path, 48000, 1, x, error))
        std::fprintf(stderr, "%s\n", error.c_str());
    return path;
}

inline int failures = 0;
inline void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

}  // namespace drum_hits_synth
