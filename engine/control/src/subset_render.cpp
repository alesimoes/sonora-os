// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/subset_render.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <set>

#include "sonora/bounce_source.h"
#include "sonora/stems.h"

namespace sonora {

namespace {

const model::Bus* find_bus(const model::Snapshot& s, model::Id id) {
    for (const model::Bus& b : s.edit->buses) {
        if (b.id == id) return &b;
    }
    return nullptr;
}

bool selected(const std::vector<model::Id>& tracks, model::Id id) {
    return std::find(tracks.begin(), tracks.end(), id) != tracks.end();
}

// Every bus a track reaches by its output or a send, and on through the
// buses' own outputs and sends. Bounded by the bus count per hop, so a loop
// in a damaged document ends.
void reach(const model::Snapshot& s, const model::TrackEdit& t, std::set<model::Id>& out) {
    std::vector<model::Id> todo;
    if (t.output != model::kMasterOutput) todo.push_back(t.output);
    for (const model::Send& send : t.sends) todo.push_back(send.bus);
    std::size_t guard = 0;
    const std::size_t limit = (s.edit->buses.size() + 1) * (s.edit->buses.size() + 1);
    while (!todo.empty() && guard++ < limit) {
        const model::Id id = todo.back();
        todo.pop_back();
        if (!out.insert(id).second) continue;
        const model::Bus* b = find_bus(s, id);
        if (b == nullptr) continue;
        if (b->output != model::kMasterOutput) todo.push_back(b->output);
        for (const model::Send& send : b->sends) todo.push_back(send.bus);
    }
}

void mute_send(model::Snapshot& s, model::Id send) {
    for (model::SendMix& m : s.mix.sends) {
        if (m.send == send) {
            m.mute = true;
            return;
        }
    }
    model::SendMix m;
    m.send = send;
    m.mute = true;
    s.mix.sends.push_back(m);
}

bool add_strip(const model::Snapshot& s, const std::string& ref, std::vector<model::Id>& out,
               std::string& why) {
    model::Id id = 0;
    bool is_bus = false;
    if (!parse_strip_ref(ref, id, is_bus)) {
        why = "\"" + ref + "\" is not a strip id (trk:<id> or bus:<id>)";
        return false;
    }
    if (!is_bus) {
        if (stems_find_track(s, id) == nullptr) {
            why = ref + " is not a track of this session";
            return false;
        }
        out.push_back(id);
        return true;
    }
    if (find_bus(s, id) == nullptr) {
        why = ref + " is not a bus of this session";
        return false;
    }
    const std::size_t before = out.size();
    for (const auto& t : s.edit->tracks) {
        if (feeds_output(s, *t, id)) out.push_back(t->id);
    }
    if (out.size() == before) {
        why = "no track goes out on " + ref;
        return false;
    }
    return true;
}

}  // namespace

bool parse_strip_ref(const std::string& ref, model::Id& id, bool& is_bus) {
    std::string digits;
    if (ref.compare(0, 4, "trk:") == 0) {
        is_bus = false;
        digits = ref.substr(4);
    } else if (ref.compare(0, 4, "bus:") == 0) {
        is_bus = true;
        digits = ref.substr(4);
    } else {
        return false;
    }
    if (digits.empty() || digits.size() > 19 ||
        !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        return false;
    }
    errno = 0;
    const unsigned long long v = std::strtoull(digits.c_str(), nullptr, 10);
    if (errno != 0 || v == 0) return false;
    id = static_cast<model::Id>(v);
    return true;
}

SubsetRequest solo_request(const std::string& strip, bool include_room) {
    SubsetRequest r;
    r.strips.push_back(strip);
    r.sends = include_room ? SubsetSends::Include : SubsetSends::Private;
    return r;
}

bool subset_tracks(const model::Snapshot& snapshot, const SubsetRequest& request,
                   std::vector<model::Id>& tracks, std::string& why) {
    tracks.clear();
    if (request.strips.empty()) {
        why = "no strip to render";
        return false;
    }
    std::vector<model::Id> asked;
    for (const std::string& ref : request.strips) {
        if (!add_strip(snapshot, ref, asked, why)) return false;
    }
    // Track order, so the same selection named in another order is the same render.
    for (const auto& t : snapshot.edit->tracks) {
        if (selected(asked, t->id) && !selected(tracks, t->id)) tracks.push_back(t->id);
    }
    return true;
}

bool subset_render_snapshot(const model::Snapshot& snapshot, const SubsetRequest& request,
                            model::Snapshot& out, std::string& why) {
    std::vector<model::Id> tracks;
    if (!subset_tracks(snapshot, request, tracks, why)) return false;
    model::Snapshot s = stem_snapshot(snapshot, Stem{std::string(), tracks});
    if (request.ignore_mute) {
        for (model::TrackMix& m : s.mix.tracks) {
            if (selected(tracks, m.track)) m.mute = false;
        }
    } else {
        for (const model::Id id : tracks) {
            const model::TrackMix* m = s.mix.find(id);
            if (m == nullptr || !m->mute) continue;
            // A muted selection renders a silent file that looks like a mistake.
            why = "trk:" + std::to_string(id) + " is muted; render with its mute ignored or leave it out";
            return false;
        }
    }
    std::set<model::Id> shared;
    if (request.sends == SubsetSends::Private) {
        for (const auto& t : snapshot.edit->tracks) {
            if (!selected(tracks, t->id)) reach(snapshot, *t, shared);
        }
    }
    if (request.sends != SubsetSends::Include) {
        for (const auto& t : snapshot.edit->tracks) {
            if (!selected(tracks, t->id)) continue;
            for (const model::Send& send : t->sends) {
                if (request.sends == SubsetSends::Exclude || shared.count(send.bus) != 0) {
                    mute_send(s, send.id);
                }
            }
        }
    }
    out = std::move(s);
    return true;
}

bool subset_range_frames(const model::Snapshot& snapshot, double start_s, double end_s,
                         model::Frames& start, model::Frames& end, std::string& why) {
    const double rate = static_cast<double>(snapshot.settings.sample_rate);
    if (!std::isfinite(start_s) || !std::isfinite(end_s) || start_s < 0.0 || end_s <= start_s ||
        rate <= 0.0) {
        why = "the range must be finite, start at 0 or later and end after it starts";
        return false;
    }
    // Rounded, so a range given in seconds lands on the frame nearest to it.
    start = static_cast<model::Frames>(std::llround(start_s * rate));
    end = static_cast<model::Frames>(std::llround(end_s * rate));
    if (end <= start) {
        why = "the range is shorter than one frame";
        return false;
    }
    return true;
}

}  // namespace sonora
