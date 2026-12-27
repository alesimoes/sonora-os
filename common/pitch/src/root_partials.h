// SPDX-License-Identifier: GPL-3.0-or-later
//
// What find_root_line hears each 10 ms: the partials under 1.5 kHz, the level,
// and how well a root explains them.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sonora::pitch::roots {

constexpr double kHopSeconds = 0.010;

struct Partial {
    double cents = 0.0;   // against A4
    double weight = 0.0;  // sqrt(amplitude / the frame's loudest), 0..1
};

struct Frame {
    double level_db = -200.0;        // of the low-passed signal, dBFS RMS
    std::vector<Partial> partials;   // by pitch
};

struct Fit {
    double score = 0.0;      // what the path is built on
    double explained = 0.0;  // 0..1: this series' share of the partials' energy
    double cents = 0.0;      // the root its partials agree on
};

// Frame i is centred on sample i * kHopSeconds * rate. False when cancelled.
bool listen(const std::vector<float>& mono, uint32_t rate, std::vector<Frame>& out, const std::atomic<bool>* cancel,
            std::atomic<int>* percent);

Fit fit_root(const Frame& f, double cents);

}  // namespace sonora::pitch::roots
