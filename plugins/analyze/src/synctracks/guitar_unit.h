// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Sync Tracks, guitars, revision 2 (brain/research/sync-tracks-guitar.md
// section 0): the compression selector (0.3) and the three repairs to the
// existing detector's output (0.4). A unit that is not compressed never
// reaches anything here, so its onsets are today's, byte for byte.
#include <atomic>
#include <cstdint>
#include <vector>

#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

// L(n): RMS level over 10 ms, hop 10 ms, in dB, summed over the members.
struct LevelCurve {
    std::vector<float> db;
    std::vector<std::uint8_t> silent;  // under the detector's silence rule (-90 dBFS)
    double hop = 480.0;                // session frames per value
};
LevelCurve level_curve(const std::vector<const std::vector<float>*>& members, double rate);

struct Compression {
    double s_db = -99.0;   // s_u = P50(L) - P95(L) over the non-silent frames
    double low = 0.0;      // low_u: share of energy under 300 Hz (design 4.6)
    double seconds = 0.0;  // non-silent audio
    bool compressed = false;
};
// `always_low` computes low_u even when s_u already rules the unit out
// (the G12 table); the detector skips it then, it costs a pass.
Compression compression(const LevelCurve& level, const std::vector<const std::vector<float>*>& members, double rate,
                        bool always_low = false);

// Repair 1's activity: the floor F = P5(L), trusted only when F <= P90 - 20 dB.
struct Activity {
    bool trusted = false;
    float floor = 0.0f, p90 = 0.0f;
    std::vector<std::uint8_t> on;  // per level frame
};
Activity activity_of(const LevelCurve& level);
bool active_after(const Activity& a, double hop, double from, double to);  // any active frame in [from, to)

// What the repairs carry from before refine_onsets to after shape_onsets.
struct GuitarState {
    GuitarRepairs which;
    OnsetPlacer placer;
    bool placed = false;
    Activity activity;
    double level_hop = 480.0;
    std::vector<double> last;  // per onset: a strum's last string, session frames (< 0: none)
    std::vector<double> spread;
};

// Repairs 1 (idle noise) and 3 (a strum's first string), on the picker's output.
void guitar_before_refine(const std::vector<float>& flux, const std::vector<float>& high, double rate,
                          const LevelCurve& level, std::vector<Onset>& onsets, GuitarState& gs);
// Repair 3's sigma and end, the gap flag (0.5) and repair 2 (harmonic changes).
bool guitar_after_shape(const std::vector<const std::vector<float>*>& members, double rate, const std::atomic<bool>* cancel,
                        GuitarState& gs, std::vector<Onset>& onsets);

// The chroma change peaks (repair 2): >= 0.2, one per 150 ms, session frames.
std::vector<std::pair<double, float>> chroma_peaks(const std::vector<float>& change, const std::vector<double>& at,
                                                   double rate);

}  // namespace sonora::analyze::synctracks
