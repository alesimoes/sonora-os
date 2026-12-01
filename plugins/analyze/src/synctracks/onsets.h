// SPDX-License-Identifier: GPL-3.0-or-later
//
// Full-rate onsets for Sync Tracks (ADR-0353 Decision 1). The beat pass's
// detector works at 11025 Hz with an 11.6 ms hop, which is right for a
// tempo and too coarse for an offset. This one runs the same log spectral
// flux (Bello et al. 2005) at the session rate, with a 512-frame Hann window
// and a 64-frame hop, and places each peak between hops by a parabola.
// Spectral, not energy: a chord change on a sustained guitar is an onset
// even when the level does not move.
//
// Every unit goes through this one detector, so its fixed latency (the
// window reaching the attack) is the same for all of them and cancels out
// of an offset. Offline; allocates.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

namespace sonora::analyze::synctracks {

constexpr int kOnsetWindow = 512;
constexpr int kOnsetHop = 64;

struct Onset {
    double frame = 0.0;     // sub-frame position in the input
    float strength = 0.0f;  // 1 = a strong onset for this material
};

// False only when `cancel` was set. Silence gives no onset.
bool detect_onsets(const std::vector<float>& x, double rate, const std::atomic<bool>* cancel,
                   std::vector<Onset>& out);

}  // namespace sonora::analyze::synctracks
