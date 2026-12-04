// SPDX-License-Identifier: GPL-3.0-or-later
//
// The New Tracks dialog's controller side (ADR-0274): rows of audio tracks
// and aux inputs made as one Compound.
#include <algorithm>
#include <memory>
#include <set>

#include "edit_controller.h"
#include "edit_controller_detail.h"
#include "new_tracks_spec.h"
#include "sonora/model/routing_ops.h"

namespace sonora::ui {

using namespace model;

namespace {

// "Audio 3", or "Kick 2" under a prefix; a lone prefixed track is just the
// prefix. A name another strip of the same kind holds is skipped.
class Namer {
public:
    // `taken` is shared by every namer of one kind in a request, so a row
    // never takes a name another row just made.
    Namer(std::set<std::string>& taken, std::string prefix, std::string fallback, bool lone)
        : taken_(taken), prefix_(std::move(prefix)), fallback_(std::move(fallback)), lone_(lone) {}

    std::string next() {
        if (!prefix_.empty() && lone_ && taken_.insert(prefix_).second) return prefix_;
        for (;;) {
            const std::string name = (prefix_.empty() ? fallback_ : prefix_) + " " + std::to_string(number_++);
            if (taken_.insert(name).second) return name;
        }
    }

private:
    std::set<std::string>& taken_;
    std::string prefix_;
    std::string fallback_;
    bool lone_;
    int number_ = 1;
};

// "h7w1": output 8, mono.
std::pair<int, int> parse_hw_token(const std::string& t) {
    const std::size_t w = t.find('w');
    return {std::stoi(t.substr(1, w - 1)), std::stoi(t.substr(w + 1))};
}

std::set<std::uint16_t> used_inputs(const Snapshot& s) {
    std::set<std::uint16_t> used;
    for (const auto& t : s.edit->tracks) {
        const TrackMix* m = s.mix.find(t->id);
        if (t->kind == TrackKind::Audio && m != nullptr) used.insert(m->input.begin(), m->input.end());
    }
    return used;
}

void reserve_picked(InputPool& pool, const NewTracksSpec& spec) {
    for (const NewTracksRow& r : spec.rows) {
        if (!r.aux && r.input >= 0) pool.reserve(r.input, r.count * (r.stereo ? 2 : 1));
    }
}

// Track `i` of the row: its picked run, the pool's next free channels, or
// the first channels when inputs are not assigned.
std::vector<std::uint16_t> row_inputs(const NewTracksRow& r, int i, bool assign, InputPool& pool) {
    const int width = r.stereo ? 2 : 1;
    std::vector<std::uint16_t> in;
    if (r.input < 0 && assign) return pool.take(width);
    const int first = r.input < 0 ? 0 : r.input + i * width;
    for (int c = 0; c < width; ++c) in.push_back(static_cast<std::uint16_t>(first + c));
    return in;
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

std::vector<std::string> EditController::new_tracks_inputs(const NewTracksSpec& spec, int capture,
                                                           const std::string& device) const {
    InputPool pool(used_inputs(snapshot()), capture);
    reserve_picked(pool, spec);
    // An aux input's input is its own bus, numbered as the Out chooser
    // would list it after the buses made before it in this request.
    int buses = 0;
    for (const Bus& b : snapshot().edit->buses) buses += b.implicit ? 0 : 1;
    std::vector<std::string> out;
    for (const NewTracksRow& r : spec.rows) {
        if (r.output == "new") ++buses;
        if (r.aux) {
            out.push_back("Bus " + std::to_string(buses + 1));
            buses += r.count;
            continue;
        }
        const int width = r.stereo ? 2 : 1;
        int first = 0;
        for (int i = 0; i < r.count; ++i) {
            const std::vector<std::uint16_t> in = row_inputs(r, i, spec.assign, pool);
            if (i == 0) first = in.front();
        }
        out.push_back(input_label(first, width, device) + (r.count > 1 ? "…" : ""));
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> EditController::new_tracks_outputs() const {
    std::vector<std::pair<std::string, std::string>> out{{"Master", "master"}};
    for (const Bus& b : snapshot().edit->buses) {
        if (!b.implicit) out.emplace_back(b.name, "b" + std::to_string(b.id));
    }
    for (const HardwareEntry& h : hardware_entries(dev_)) {
        out.emplace_back(h.label, "h" + std::to_string(h.first) + "w" + std::to_string(h.width));
    }
    return out;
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
    if (!check_new_tracks_inputs(spec, capture, why, dev_.device)) {
        why += ". No track was made.";
        return false;
    }
    InputPool pool(used_inputs(s), capture);
    reserve_picked(pool, spec);

    // Outputs: each "new" row makes one bus, ahead of its tracks.
    int fresh = 0;
    for (const NewTracksRow& r : spec.rows) fresh += r.output == "new" ? 1 : 0;
    if (s.edit->buses.size() + static_cast<std::size_t>(aux + fresh) > kMaxBuses) {
        why = "a session holds at most " + std::to_string(kMaxBuses) + " aux inputs";
        return false;
    }
    std::vector<Member> members;
    std::vector<Id> added;
    // A device output is a path bus RouteToHardware finds or makes, so it is
    // applied right after the tracks exist (a second undo step, ADR-0273).
    std::vector<std::pair<Id, std::pair<int, int>>> to_hardware;
    for (const NewTracksRow& row : spec.rows) {
        Id out = kMasterOutput;
        std::pair<int, int> hw{-1, 0};
        if (row.output == "new") {
            AddBus b;
            b.bus = doc_.reserve_id();
            b.name = bus_namer.next();
            out = b.bus;
            members.push_back(std::move(b));
        } else if (row.output[0] == 'h') {
            hw = parse_hw_token(row.output);
        } else if (row.output != "master") {
            out = static_cast<Id>(std::stoull(row.output.substr(1)));
            const auto& bs = s.edit->buses;
            if (std::none_of(bs.begin(), bs.end(), [out](const Bus& b) { return b.id == out; })) {
                why = "that aux input is gone; pick the output again. No track was made.";
                return false;
            }
        }
        // A row's own name numbers on its own; the spec's prefix is shared.
        Namer own_track(track_names, row.name, "Audio", row.count == 1);
        Namer own_bus(bus_names, row.name, "Aux", row.count == 1);
        const bool own = !row.name.empty();
        for (int i = 0; i < row.count; ++i) {
            if (row.aux) {
                AddBus b;
                b.bus = doc_.reserve_id();
                b.name = own ? own_bus.next() : bus_namer.next();
                const Id bus_id = b.bus;
                members.push_back(std::move(b));
                if (out != kMasterOutput) members.push_back(SetOutput{bus_id, out});
                if (hw.first >= 0) to_hardware.push_back({bus_id, hw});
                continue;
            }
            AddTrack a;
            a.track = doc_.reserve_id();
            a.playlist = doc_.reserve_id();
            a.name = own ? own_track.next() : track_namer.next();
            a.playlist_name = a.name + ".01";
            a.channels = row.stereo ? 2 : 1;
            a.mix.input = row_inputs(row, i, spec.assign, pool);
            added.push_back(a.track);
            const Id track_id = a.track;
            members.push_back(std::move(a));
            if (out != kMasterOutput) members.push_back(SetOutput{track_id, out});
            if (hw.first >= 0) to_hardware.push_back({track_id, hw});
        }
    }
    if (members.size() + 1 > kMaxCompoundMembers) {
        why = "that needs " + std::to_string(members.size() + 1) + " changes; at most " +
              std::to_string(kMaxCompoundMembers) + " in one edit. No track was made.";
        return false;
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
    for (const auto& r : to_hardware) {
        std::string refused;
        if (doc_.submit(RouteToHardware{r.first, static_cast<std::uint16_t>(r.second.first),
                                        static_cast<std::uint8_t>(r.second.second)}, refused)) {
            continue;
        }
        // The tracks stand, on the Master; the operator must see why.
        if (note != nullptr) *note = refused + ". The new tracks are on the Master.";
        return true;
    }
    if (note != nullptr && pool.overflow() > 0 && spec.assign) {
        *note = std::to_string(pool.overflow()) + (pool.overflow() == 1 ? " new track is" : " new tracks are") +
                " on inputs the audio device does not have (it has " + std::to_string(capture) +
                "); they will record silence until you route them in I/O Setup.";
    }
    return true;
}

}  // namespace sonora::ui
