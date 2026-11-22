// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cstdlib>
#include <set>

#include "plan_args.h"
#include "track_plan.h"

namespace sonora::agent::ssp {

using namespace plan_args;

bool parse_object_id(const std::string& text, const char* prefix, model::Id& out) {
    const std::string head = std::string(prefix) + ":";
    if (text.size() <= head.size() || text.compare(0, head.size(), head) != 0) return false;
    model::Id n = 0;
    for (std::size_t i = head.size(); i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9' || n > (UINT64_MAX - 9) / 10) return false;
        n = n * 10 + static_cast<model::Id>(text[i] - '0');
    }
    out = n;
    return n != 0;
}

std::string object_id(const char* prefix, model::Id id) {
    return std::string(prefix) + ":" + std::to_string(id);
}

namespace {

// Capture channels the audio tracks already take, from 0.
std::set<std::uint16_t> used_inputs(const model::Snapshot& s) {
    std::set<std::uint16_t> used;
    for (const auto& t : s.edit->tracks) {
        if (t->kind != model::TrackKind::Audio) continue;
        if (const model::TrackMix* m = s.mix.find(t->id))
            used.insert(m->input.begin(), m->input.end());
    }
    return used;
}

// The next free capture channels for `width` (1 or 2): a stereo track takes
// the next free odd-aligned pair (1-2, 3-4) when there is one.
std::vector<std::uint16_t> take_inputs(std::set<std::uint16_t>& used, int width) {
    std::uint16_t c = 0;
    if (width == 2) {
        while (used.count(c) || used.count(static_cast<std::uint16_t>(c + 1))) c += 2;
    } else {
        while (used.count(c)) ++c;
    }
    std::vector<std::uint16_t> out;
    for (int i = 0; i < width; ++i) {
        out.push_back(static_cast<std::uint16_t>(c + i));
        used.insert(static_cast<std::uint16_t>(c + i));
    }
    return out;
}

std::string track_name(const std::string& prefix, int count, int index,
                       std::set<std::string>& names, std::size_t existing) {
    if (count == 1 && !prefix.empty() && names.count(prefix) == 0) {
        names.insert(prefix);
        return prefix;
    }
    const std::string base = prefix.empty() ? "Audio" : prefix;
    std::size_t n = existing + static_cast<std::size_t>(index) + 1;
    std::string name = base + " " + std::to_string(n);
    while (names.count(name)) name = base + " " + std::to_string(++n);
    names.insert(name);
    return name;
}

const model::TrackEdit* find_track(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

bool track_argument(const PlanInput& in, const char* key, model::Id& id, TrackPlan& refusal) {
    if (!parse_object_id(text(in.args, key), "trk", id) || !find_track(in.session, id)) {
        refusal = refuse(text(in.args, key) + " is not a track of this session; read it from ssp://session");
        return false;
    }
    return true;
}

}  // namespace

TrackPlan plan_track_add(const PlanInput& in) {
    const int count = static_cast<int>(integer(in.args, "count", 1));
    const int width = text(in.args, "channels") == "stereo" ? 2 : 1;
    const std::string prefix = text(in.args, "name");
    std::set<std::uint16_t> used = used_inputs(in.session);
    // A first channel the caller picked is the operator's 1-based "In 3".
    const std::int64_t first = integer(in.args, "input", 0);
    if (first > 0) {
        for (std::int64_t c = first - 1; c < first - 1 + static_cast<std::int64_t>(count) * width; ++c)
            if (used.count(static_cast<std::uint16_t>(c)))
                return refuse("capture input " + std::to_string(c + 1) +
                              " is already taken by another track; leave input out to take the next free one");
    }
    std::set<std::string> names;
    for (const auto& t : in.session.edit->tracks) names.insert(t->name);
    const std::size_t existing = in.session.edit->tracks.size();

    TrackPlan plan;
    model::Id id = in.next_id;
    for (int i = 0; i < count; ++i) {
        model::AddTrack add;
        add.track = id++;
        add.playlist = id++;
        add.channels = static_cast<std::uint16_t>(width);
        add.kind = model::TrackKind::Audio;
        add.name = track_name(prefix, count, i, names, existing);
        add.playlist_name = add.name + "_01";
        // The model refuses an audio track without one capture channel per
        // track channel (mix.input); the agent never has to name them.
        if (first > 0) {
            for (int c = 0; c < width; ++c)
                add.mix.input.push_back(
                    static_cast<std::uint16_t>(first - 1 + static_cast<std::int64_t>(i) * width + c));
        } else {
            add.mix.input = take_inputs(used, width);
        }
        plan.ops.emplace_back(std::move(add));
    }
    return plan;
}

TrackPlan plan_track_reorder(const PlanInput& in) {
    model::Id track = 0;
    TrackPlan bad;
    if (!track_argument(in, "track", track, bad)) return bad;
    std::vector<model::Id> order;
    for (const auto& t : in.session.edit->tracks) order.push_back(t->id);
    const std::int64_t at = integer(in.args, "position", 1);
    if (at < 1 || at > static_cast<std::int64_t>(order.size()))
        return refuse("position " + std::to_string(at) + " is outside 1.." + std::to_string(order.size()));
    order.erase(std::find(order.begin(), order.end(), track));
    order.insert(order.begin() + (at - 1), track);
    TrackPlan plan;
    model::ReorderTracks op;
    op.order = std::move(order);
    plan.ops.emplace_back(std::move(op));
    return plan;
}

TrackPlan plan_strip_rename(const PlanInput& in) {
    model::Id track = 0;
    TrackPlan bad;
    if (!track_argument(in, "strip", track, bad)) return bad;
    TrackPlan plan;
    model::SetTrackName op;
    op.track = track;
    op.name = text(in.args, "name");
    plan.ops.emplace_back(std::move(op));
    return plan;
}

TrackPlan plan_strip_colour(const PlanInput& in) {
    model::Id track = 0;
    TrackPlan bad;
    if (!track_argument(in, "strip", track, bad)) return bad;
    TrackPlan plan;
    model::SetTrackColour op;
    op.track = track;
    op.colour = static_cast<std::uint8_t>(integer(in.args, "colour", 0));
    plan.ops.emplace_back(std::move(op));
    return plan;
}

}  // namespace sonora::agent::ssp
