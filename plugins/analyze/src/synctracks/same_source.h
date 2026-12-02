// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Sync Tracks, guitars, revision 3: same source (brain/research/
// sync-tracks-guitar.md 0.6 and 00.5). Two compressed units whose heads sit
// within a millisecond of one another are one source (a DI and its amp, two
// microphones): they are edited as one, the anchor's edits on both.
#include <cstddef>
#include <string>
#include <vector>

#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

struct SourceLink {
    std::size_t anchor = 0, follower = 0;
    double lag = 0.0;    // follower - anchor, frames: reported, never changed
    double tight = 0.0;  // 0.6's statistic
    bool linked = false; // tight >= 0.5; 0.25 to 0.5 is reported "unsure" until GCC-PHAT is built
};

// tight = pairs of mutually nearest strong heads (within 30 ms after the
// coarse lag) with |d - median d| <= 1 ms, over min(n_A, n_B).
double source_tightness(const std::vector<Onset>& a, const std::vector<Onset>& b, double rate, double max_lag, double& lag);

// Every pair of compressed units at tight >= 0.25; the anchor is the side
// with more strong heads (the audible member, 6.2).
std::vector<SourceLink> source_links(const std::vector<const std::vector<Onset>*>& units, double rate, double max_lag);

// 00.4 rule 3, same-source condition: an anchor onset may start a piece
// only when the follower has a strong head within 1 ms of it after the lag.
void confirm_heads(std::vector<Onset>& anchor, const std::vector<Onset>& follower, double lag, double rate);

}  // namespace sonora::analyze::synctracks
