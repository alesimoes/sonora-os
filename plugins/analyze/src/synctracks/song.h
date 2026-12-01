// SPDX-License-Identifier: GPL-3.0-or-later
//
// The song-wide half of Sync Tracks pass 1 (design 4.6, 5.1, 5.4, 5.5):
// every unit's decimated mono goes into the mix, the pitched units' into
// the pitched mix, and the four units with the most strong, percussive
// onsets keep theirs for a beat pass of their own. Then the tempo sources,
// the reference choice and the key. Decimated to the beat and key passes'
// 11025 Hz, so five minutes of mix is 13 MB.
#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_report.h"
#include "synctracks/onsets.h"
#include "synctracks/tempo.h"

namespace sonora::analyze::synctracks {

struct UnitFeatures {
    std::vector<Onset> onsets;
    std::size_t strong = 0;
    double perc = 0.0;          // share of strong onsets that are transient
    std::int64_t frames = 0;
    bool has_beat = false;      // one of the top units, its beat pass found a beat
    TempoSource beat;
};

constexpr double kSongRate = 11025.0;
constexpr std::size_t kTopUnits = 4;

class SongAccumulator {
public:
    explicit SongAccumulator(double rate) : rate_(rate) {}
    // After the unit's onsets and perc are known.
    void add(std::size_t unit, const std::vector<std::vector<float>>& members, const UnitFeatures& f);
    // The beat pass on the mix and the kept units; fills each kept unit's
    // `beat`. The mix counts with the largest unit's N (5.1).
    bool tempo_sources(std::vector<UnitFeatures>& units, const std::atomic<bool>* cancel,
                       std::vector<TempoSource>& out) const;
    // From the pitched mix only: a key read from drums is noise (5.5). Empty
    // when no unit is pitched.
    void key(SyncReport& r) const;

private:
    struct Kept {
        std::size_t unit;
        double score;
        std::vector<float> audio;
    };
    double rate_;
    std::vector<float> mix_, pitched_;
    bool any_pitched_ = false;
    std::vector<Kept> top_;
};

// Auto (5.4): over the units with a beat, c * log(1 + N) * (0.25 + perc) *
// tight^2 * cover. Returns units.size() with `error` set when no unit
// qualifies.
std::size_t auto_reference(const std::vector<UnitFeatures>& units, const std::vector<double>& beats, double rate,
                           bool click, double& tightness_out, std::string& error);

}  // namespace sonora::analyze::synctracks
