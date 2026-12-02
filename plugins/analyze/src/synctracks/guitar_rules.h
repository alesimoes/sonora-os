// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Sync Tracks, guitars, revision 3: what moves in a compressed unit
// (brain/research/sync-tracks-guitar.md 00.4). Per phrase: a constant by
// consensus (rule 1) moves the whole phrase when no cut is admitted (rule
// 2); the fit's cuts stand only where rule 3 let an onset start a piece; a
// unit with neither is left alone with its reason (rule 4).
#include <cstdint>
#include <string>
#include <vector>

#include "synctracks/fit.h"
#include "synctracks/matching.h"
#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

struct GuitarPhrase {
    int phrase = 0;
    double start = 0.0;            // its first own onset, frames
    double l0 = 0.0;               // 6.2's coarse lag on the phrase's onsets, frames
    bool l0_ok = false;            // accepted by 6.2 rule 3 alone (one candidate)
    std::size_t matched = 0, inliers = 0, beating = 0;
    double c = 0.0, se = 0.0;      // the constant and its standard error, frames
    bool rhythm = false;           // 6.3 passes on the phrase
    bool known = false;            // rule 1
    bool cut = false;              // rule 3 admitted a cut inside it
    std::int64_t shift = 0;        // applied when offset only, frames
    std::string reason;            // rule 4, when it neither moves nor cuts
};

struct GuitarRuling {
    bool compressed = false;
    std::size_t beating_ignored = 0;
    std::vector<GuitarPhrase> phrases;
    std::string reason;  // rule 4's first reason, when nothing moves
};

// A compressed unit carries phrases on its onsets (guitar_zones.cpp).
bool is_compressed_unit(const std::vector<Onset>& all);

// `on` the unit's own onsets (own_onsets), `m` its matches with wanted
// shifts, `fit` fit_pieces' result on them. Writes the pieces to use.
void guitar_pieces(const std::vector<Onset>& all, const std::vector<Onset>& on, const std::vector<Target>& targets,
                   const std::vector<Match>& m, const FitSettings& s, bool keep_feel, const std::vector<Piece>& fit,
                   std::vector<Piece>& out, GuitarRuling& g);

}  // namespace sonora::analyze::synctracks
