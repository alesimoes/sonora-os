// SPDX-License-Identifier: GPL-3.0-or-later
#include "group_mix.h"

#include <algorithm>
#include <utility>

#include "fader_taper.h"

namespace sonora::ui {

using namespace model;

namespace {

float in_fader_range(float db, float now_db) {
    return std::clamp(db, std::min(kFaderSilenceDb, now_db), std::max(kFaderMaxDb, now_db));
}

}  // namespace

std::vector<Member> group_mix_members(const Snapshot& s, Member leader,
                                      std::vector<TrackMix> tracks, std::vector<BusMix> buses) {
    std::vector<Member> members;
    members.push_back(std::move(leader));
    for (TrackMix& f : tracks) {
        if (const TrackMix* now = s.mix.find(f.track)) {
            f.gain_db = in_fader_range(f.gain_db, now->gain_db);
        }
        members.push_back(SetMix{f});
    }
    for (BusMix& f : buses) {
        if (const BusMix* now = s.mix.find_bus(f.bus)) {
            f.gain_db = in_fader_range(f.gain_db, now->gain_db);
        }
        members.push_back(SetBusMix{f});
    }
    return members;
}

}  // namespace sonora::ui
