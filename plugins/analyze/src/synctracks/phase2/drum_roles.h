// SPDX-License-Identifier: GPL-3.0-or-later
//
// Phase 2, the kit (design 18.1): each track's drum role, by the band of
// each hit's rise (5A.1), the names only breaking ties; the onsets of each
// that are hits of its own drum; and the proposed kit membership, from the
// names and groups first (kit_names.h).
#pragma once

#include <vector>

#include "synctracks/phase2/phase2_types.h"

namespace sonora::analyze::synctracks::phase2 {

// One onset's band profile over the 40 ms after its peak.
struct HitProfile {
    double sub = 0.0, low = 0.0, mid = 0.0, high = 0.0;  // shares, sum 1 (< 100, 100-400, 400-4k, > 4 kHz)
    double decay = 0.0;  // the quietest 20 ms of 150-350 ms after, over the mean power of 0-40 ms
    double amp = 0.0;    // RMS of the 20 ms after the peak
};

// A track with its onsets and per-onset class, the input of the backbone.
struct TrackHits {
    std::uint64_t id = 0;
    const std::vector<float>* audio = nullptr;
    std::vector<Onset> onsets;
    std::vector<HitProfile> profiles;
    std::vector<DrumRole> classes;  // per onset
};

HitProfile hit_profile(const std::vector<float>& x, const std::vector<float>& lp100, const std::vector<float>& lp400,
                       const std::vector<float>& hp4k, double peak, double rate);

// The class of one hit by its profile alone (none: not a drum hit).
DrumRole classify_hit(const HitProfile& p);

// Onset `j`'s decay for the held-note rule. `p.decay` unchanged, except for a
// low hit whose 150-350 ms span holds exactly one later stroke (a pair, not a
// run): then the fall of its own tail before that stroke is carried out to
// the end of the span.
double pair_decay(const std::vector<float>& x, const std::vector<Onset>& onsets, std::size_t j, const HitProfile& p,
                  double rate);

// The role a name suggests (BMB, KICK, CX, SN, T1, TOM, CH, HH, OVERS, OH,
// ROOM ...), or none.
DrumRole role_from_name(const std::string& name);

// Detects the onsets (`name`: the hint used, in.name or the session's), profiles every one and decides the track's role.
// False only when cancelled.
bool track_role(const DrumTrackInput& in, const std::string& name, double rate, const std::atomic<bool>* cancel, TrackRole& role, TrackHits& hits);

// Fills proposed / in_kit / linked_to (18.1), and returns the kit used.
// Proposed comes from the names and groups (kit_names.h; settings.track_groups):
// the timbre proposes only in a session where nothing is named as a drum,
// and never an other instrument's track. The operator's kit_ids decide in_kit.
// A track neither proposed nor in the kit loses its timbre role.
std::vector<std::uint64_t> kit_membership(std::vector<TrackRole>& roles, const std::vector<TrackHits>& hits,
                                          const Phase2Settings& settings, double max_lag_frames, bool& confirmed);

}  // namespace sonora::analyze::synctracks::phase2
