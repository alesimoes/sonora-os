// SPDX-License-Identifier: GPL-3.0-or-later
//
// The New Tracks dialog's controller side (ADR-0262): rows of audio tracks
// and aux inputs made as one Compound.
#include <algorithm>
#include <set>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "new_tracks_spec.h"

namespace sonora::ui {

using namespace model;

namespace {

// "Audio 3", or "Kick 2" under a prefix; a lone prefixed track is just the
// prefix. A name another strip of the same kind holds is skipped.
class Namer {
public:
    Namer(std::set<std::string> taken, std::string prefix, std::string fallback, bool lone)
        : taken_(std::move(taken)), prefix_(std::move(prefix)), fallback_(std::move(fallback)), lone_(lone) {}

    std::string next() {
        if (!prefix_.empty() && lone_ && taken_.insert(prefix_).second) return prefix_;
        for (;;) {
            const std::string name = (prefix_.empty() ? fallback_ : prefix_) + " " + std::to_string(number_++);
            if (taken_.insert(name).second) return name;
        }
    }

private:
    std::set<std::string> taken_;
    std::string prefix_;
    std::string fallback_;
    bool lone_;
    int number_ = 1;
};

std::set<std::uint16_t> used_inputs(const Snapshot& s) {
    std::set<std::uint16_t> used;
    for (const auto& t : s.edit->tracks) {
        const TrackMix* m = s.mix.find(t->id);
        if (t->kind == TrackKind::Audio && m != nullptr) used.insert(m->input.begin(), m->input.end());
    }
    return used;
}

}  // namespace

bool EditController::new_tracks(int count, std::string& why) {
    if (count < 1 || count > kMostNewTracks) {
        why = "make 1 to " + std::to_string(kMostNewTracks) + " tracks at a time";
        return false;
    }
    return new_tracks(NewTracksSpec::mono(count), 0, why);
}

int EditController::free_input_count(int capture) const {
    const std::set<std::uint16_t> used = used_inputs(snapshot());
    int free = 0;
    for (int c = 0; c < capture; ++c) free += used.count(static_cast<std::uint16_t>(c)) == 0 ? 1 : 0;
    return free;
}

bool EditController::new_tracks(const NewTracksSpec& spec, int capture, std::string& why,
                                std::string* note) {
    const int total = spec.total();
    if (spec.rows.empty() || total < 1 || total > kMostNewTracks) {
        why = "make 1 to " + std::to_string(kMostNewTracks) + " tracks at a time";
        return false;
    }
    const Snapshot& s = snapshot();
    const auto& tracks = s.edit->tracks;
    int aux = 0;
    for (const NewTracksRow& r : spec.rows) aux += r.aux ? r.count : 0;
    if (s.edit->buses.size() + static_cast<std::size_t>(aux) > kMaxBuses) {
        why = "a session holds at most " + std::to_string(kMaxBuses) + " aux inputs";
        return false;
    }
    std::set<std::string> track_names;
    std::set<std::string> bus_names;
    for (const auto& t : tracks) track_names.insert(t->name);
    for (const Bus& b : s.edit->buses) bus_names.insert(b.name);
    const bool lone = total == 1;
    Namer track_namer(track_names, spec.prefix, "Audio", lone);
    Namer bus_namer(bus_names, spec.prefix, "Aux", lone);
    InputPool pool(used_inputs(s), capture);

    std::vector<Member> members;
    std::vector<Id> added;
    for (const NewTracksRow& row : spec.rows) {
        for (int i = 0; i < row.count; ++i) {
            if (row.aux) {
                AddBus b;
                b.bus = doc_.reserve_id();
                b.name = bus_namer.next();
                members.push_back(std::move(b));
                continue;
            }
            AddTrack a;
            a.track = doc_.reserve_id();
            a.playlist = doc_.reserve_id();
            a.name = track_namer.next();
            a.playlist_name = a.name + ".01";
            a.channels = row.stereo ? 2 : 1;
            if (spec.assign) {
                a.mix.input = pool.take(a.channels);
            } else {
                for (int c = 0; c < a.channels; ++c) a.mix.input.push_back(static_cast<std::uint16_t>(c));
            }
            added.push_back(a.track);
            members.push_back(std::move(a));
        }
    }
    const int n = static_cast<int>(tracks.size());
    const int at = sel_.track >= 0 && sel_.track < n ? sel_.track + 1 : n;
    if (at < n && !added.empty()) {
        std::vector<Id> order = track_order(*s.edit);
        order.insert(order.begin() + at, added.begin(), added.end());
        members.push_back(ReorderTracks{std::move(order)});
    }
    if (!submit(Compound{std::move(members), total == 1 ? "New Track" : "New Tracks"}, why)) return false;
    if (!added.empty()) select_track(at);
    if (note != nullptr && pool.overflow() > 0 && spec.assign) {
        *note = std::to_string(pool.overflow()) + (pool.overflow() == 1 ? " new track is" : " new tracks are") +
                " on inputs the audio device does not have (it has " + std::to_string(capture) +
                "); they will record silence until you route them in I/O Setup.";
    }
    return true;
}

}  // namespace sonora::ui
