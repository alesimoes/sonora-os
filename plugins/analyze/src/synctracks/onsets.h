// SPDX-License-Identifier: GPL-3.0-or-later
//
// Full-rate onsets for Sync Tracks (design: brain/research/
// sync-tracks-algorithm.md 4.1 to 4.5). The beat pass's detector works at
// 11025 Hz with an 11.6 ms hop, right for a tempo and too coarse for an
// offset. This one runs log spectral flux (Bello et al. 2005) at the
// session rate, with a window near 10.7 ms and a hop near 1.33 ms whatever
// the rate, and places each peak between hops by a parabola. Spectral, not
// energy: a chord change on a sustained guitar is an onset even when the
// level does not move.
//
// A unit of several tracks is detected on the sum of its members' flux
// curves (4.5): log flux is a magnitude, so an inverted member or a snare
// bottom cannot cancel it, as it would in a mono sum.
//
// Each onset then gets the attack's `start` and `end` from a 2 ms energy
// envelope around it (4.3, M2): the join guards use those, not the flux
// peak, so a crossfade never reaches into an attack and a replayed tail
// never starts inside the previous hit. Offline; allocates.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

namespace sonora::analyze::synctracks {

struct FluxParams {
    int window = 512;
    int hop = 64;
};

// 512/64 up to 50 kHz, 1024/128 up to 100 kHz, 2048/256 above (4.1).
FluxParams flux_params(double rate);

struct Onset {
    double peak = 0.0;        // flux peak, session frames: the timing anchor
    double start = 0.0;       // the attack begins: the latest a join may end
    double end = 0.0;         // the attack is over: the earliest a join may start after it
    float strength = 0.0f;    // 0..1; >= 0.3 is "strong"
    float sigma = 0.0f;       // timing uncertainty, frames
    bool transient = false;   // a sharp rise in level follows (9 dB)
    bool high_band = false;   // placed from the high-band flux (4.2b); else sigma is doubled
    float amp = 0.0f;         // A_i: amplitude of its power rise (4.2c)
    bool foreign = false;     // not the unit's own sound: ignored (4.2c)
};

constexpr float kStrongOnset = 0.3f;

// The log flux of one signal, one value per hop. False only when `cancel`
// was set.
bool onset_flux(const std::vector<float>& x, double rate, const std::atomic<bool>* cancel, std::vector<float>& flux);

// The same frames, with the timing band's flux as well (4.2b: from
// 1.5 kHz, a quarter-length window on the same centres). `high` may be null.
bool onset_flux(const std::vector<float>& x, double rate, const std::atomic<bool>* cancel, std::vector<float>& flux,
                std::vector<float>* high);

// Peaks of a flux curve (one track's, or the sum of a unit's members'),
// with `start`/`end` at the soft defaults until shape_onsets runs.
std::vector<Onset> pick_onsets(const std::vector<float>& flux, double rate);

// Detection on `flux`, position from `high` where it has its own peak
// near (4.2b, M12). `high` may be null: full-band positions.
std::vector<Onset> pick_onsets(const std::vector<float>& flux, const std::vector<float>* high, double rate);

// Attack geometry from the members' audio (4.3): `start` the earliest and
// `end` the latest over the members that show the onset, `transient` and
// `sigma` from the loudest of them.
void shape_onsets(const std::vector<const std::vector<float>*>& members, double rate, std::vector<Onset>& onsets);

// The three steps over a unit's members. False only when cancelled.
bool detect_onsets(const std::vector<std::vector<float>>& members, double rate, const std::atomic<bool>* cancel,
                   std::vector<Onset>& out);

// The second pick (4.2c, S21b): the same, with the detection function set
// to 0 within +-mask_half frames of each position in `mask` (the spike's
// onsets), so what a louder foreign onset hid inside its peak window is
// picked. Recomputes the flux (deviation: not kept from pass 1, which
// would hold about 1.8 MB per 5-min unit for a rare case).
bool detect_onsets(const std::vector<std::vector<float>>& members, double rate, const std::atomic<bool>* cancel,
                   std::vector<Onset>& out, const std::vector<double>& mask, double mask_half);

std::size_t strong_count(const std::vector<Onset>& v);

}  // namespace sonora::analyze::synctracks
