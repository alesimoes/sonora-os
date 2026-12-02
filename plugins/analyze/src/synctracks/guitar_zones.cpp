// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/guitar_zones.h"

#include <algorithm>
#include <cstddef>

namespace sonora::analyze::synctracks {

namespace {

// 00.3: the support rule rejects nothing on regular playing (chugs 58/58,
// riff 30/30, strums 21/21, real pairs unchanged) and half the onsets of a
// held high-gain chord (43/84), so a rejection marks beating; 500 ms joins
// the bursts of one held chord, 150 ms covers the burst either side.
constexpr double kZoneLink = 0.500, kZoneWiden = 0.150;
// 00.4 rule 3: no zone within 300 ms before a cut candidate.
constexpr double kZoneBefore = 0.300;
// 00.4: phrases are activity separated by at least 400 ms.
constexpr double kPhraseGap = 0.400;
constexpr float kClearPick = 0.5f;

bool inside(const std::vector<std::pair<double, double>>& z, double t, double lo_pad, double hi_pad) {
    for (const auto& r : z)
        if (t >= r.first - lo_pad && t <= r.second + hi_pad) return true;
    return false;
}

// Phrase index per level frame: it steps after every inactive run of at
// least 400 ms that follows activity.
std::vector<int> phrase_frames(const Activity& a, double level_hop, double rate) {
    std::vector<int> id(a.on.size(), 0);
    if (!a.trusted) return id;
    const std::size_t gap = std::size_t(std::max(1.0, kPhraseGap * rate / level_hop));
    int phrase = 0;
    bool seen = false;
    std::size_t idle = 0;
    for (std::size_t k = 0; k < a.on.size(); ++k) {
        if (a.on[k]) {
            if (seen && idle >= gap) ++phrase;
            seen = true;
            idle = 0;
        } else {
            ++idle;
        }
        id[k] = phrase;
    }
    return id;
}

}  // namespace

std::vector<std::pair<double, double>> beating_zones(std::vector<double> rejected, double rate) {
    std::vector<std::pair<double, double>> z;
    std::sort(rejected.begin(), rejected.end());
    const double link = kZoneLink * rate, widen = kZoneWiden * rate;
    for (double t : rejected) {
        if (!z.empty() && t - (z.back().second - widen) <= link) {
            z.back().second = t + widen;
            continue;
        }
        z.push_back({t - widen, t + widen});
    }
    return z;
}

void mark_guitar_onsets(const std::vector<std::pair<double, double>>& zones, const Activity& activity, double level_hop,
                        double rate, std::vector<Onset>& onsets) {
    const double widen = kZoneWiden * rate, before = kZoneBefore * rate;
    const std::vector<int> phrase = phrase_frames(activity, level_hop, rate);
    for (Onset& o : onsets) {
        // The core of a zone is [first + widen, last - widen]: an onset there
        // is beating whatever its strength; in the widening a clear pick stays.
        const bool core = inside(zones, o.peak, -widen, -widen);
        o.beating = inside(zones, o.peak, 0.0, 0.0) && (core || o.strength < kClearPick);
        const std::size_t f = std::size_t(std::max(0.0, o.peak / level_hop));
        o.phrase = phrase.empty() ? 0 : phrase[std::min(f, phrase.size() - 1)];
        // Rule 3: a clear pick, timed on the timing band, with no zone over
        // it or in the 300 ms before it.
        o.no_cut = o.strength < kClearPick || !o.high_band || o.beating || inside(zones, o.peak, 0.0, before);
    }
}

}  // namespace sonora::analyze::synctracks
