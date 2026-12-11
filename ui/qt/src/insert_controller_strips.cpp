// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strips InsertController edits beyond the tracks (ADR-0244): each aux
// return and the Master, as the chain the engine hosts for them. Kept out of
// insert_controller.cpp, which is long enough.
#include "insert_controller.h"

#include "sonora/model/insert_strips.h"

namespace sonora::ui {

using namespace model;

const TrackEdit* InsertController::track(int index) const {
    const Snapshot& s = snapshot();
    const auto& ts = s.edit->tracks;
    if (index < 0) return nullptr;
    if (index < static_cast<int>(ts.size())) return ts[static_cast<std::size_t>(index)].get();
    if (strips_of_ != s.edit) {
        // Held, so the address is never another state's while it is the key.
        strips_of_ = s.edit;
        strips_.clear();
        for (const Bus& b : s.edit->buses) strips_.push_back(bus_chain_track(b));
        strips_.push_back(master_chain_track(*s.edit));
    }
    const auto i = static_cast<std::size_t>(index) - ts.size();
    return i < strips_.size() ? strips_[i].get() : nullptr;
}

int InsertController::strip_count() const {
    const EditState& e = *snapshot().edit;
    return static_cast<int>(e.tracks.size() + e.buses.size() + 1);
}

std::string InsertController::strip_name(int index) const {
    const TrackEdit* t = track(index);
    return t != nullptr ? t->name : std::string();
}

uint16_t InsertController::strip_channels(int index) const {
    const TrackEdit* t = track(index);
    return t != nullptr ? t->channels : 2;
}

Id InsertController::strip_id(int index) const {
    const EditState& e = *snapshot().edit;
    const auto tracks = static_cast<int>(e.tracks.size());
    const auto buses = static_cast<int>(e.buses.size());
    if (index < 0) return kNoId;
    if (index < tracks) return e.tracks[static_cast<std::size_t>(index)]->id;
    if (index < tracks + buses) return e.buses[static_cast<std::size_t>(index - tracks)].id;
    return index == tracks + buses ? kMasterOutput : kNoId;
}

int InsertController::strip_index(Id op_id) const {
    const EditState& e = *snapshot().edit;
    const auto tracks = static_cast<int>(e.tracks.size());
    if (op_id == kMasterOutput) return tracks + static_cast<int>(e.buses.size());
    for (std::size_t t = 0; t < e.tracks.size(); ++t) {
        if (e.tracks[t]->id == op_id) return static_cast<int>(t);
    }
    for (std::size_t b = 0; b < e.buses.size(); ++b) {
        if (e.buses[b].id == op_id) return tracks + static_cast<int>(b);
    }
    return -1;
}

const Insert* InsertController::find(Id insert, int* track_index) const {
    const int n = strip_count();
    for (int t = 0; t < n; ++t) {
        const TrackEdit* tr = track(t);
        if (tr == nullptr) continue;
        for (const Insert& in : tr->inserts) {
            if (in.id != insert) continue;
            if (track_index != nullptr) *track_index = t;
            return &in;
        }
    }
    return nullptr;
}

const InsertController::TrackState* InsertController::state_of(int index) const {
    const int tracks = track_count();
    if (index < 0) return nullptr;
    if (index < tracks) {
        return index < static_cast<int>(tracks_.size()) ? &tracks_[static_cast<std::size_t>(index)]
                                                        : nullptr;
    }
    const int buses = static_cast<int>(snapshot().edit->buses.size());
    if (chains_.empty()) return nullptr;
    // The Master's is the last row whatever the engine's bus count; a bus
    // the engine has not published yet reads as nothing.
    if (index == tracks + buses) return &chains_.back();
    const auto b = static_cast<std::size_t>(index - tracks);
    return b + 1 < chains_.size() ? &chains_[b] : nullptr;
}

}  // namespace sonora::ui
