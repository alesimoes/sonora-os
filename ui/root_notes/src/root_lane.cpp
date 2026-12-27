// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_root_notes/root_lane.h"

#include <algorithm>

namespace sonora::ui_root_notes {

bool is_root_plugin(const model::PluginRef& plugin) {
    // The mono bundle has an id of its own. A VST3 one has only a class id, and
    // its name to go by.
    if (plugin.format == model::PluginFormat::Lv2)
        return plugin.id == "urn:sonora:native:root" || plugin.id == "urn:sonora:native:root-mono";
    return plugin.name.rfind("AS Root", 0) == 0;
}

std::vector<model::AutomationPoint> lane_points(const RootMap& map) {
    std::vector<model::AutomationPoint> out;
    std::int64_t open_until = -1;   // where the note before ends, still to be closed
    const auto close = [&out](std::int64_t at) { out.push_back({at, 0.0f}); };
    for (const MapNote& n : map.notes()) {
        if (n.muted) continue;
        const float hz = float(n.hz);
        // A step is two points at one frame: the value before, the value after.
        // Where two notes meet, the end of the first is already the "before".
        if (open_until != n.start) {
            if (open_until >= 0) close(open_until);
            if (n.start > 0) out.push_back({n.start, 0.0f});
        }
        out.push_back({n.start, hz});
        out.push_back({n.end, hz});
        open_until = n.end;
    }
    if (open_until >= 0) close(open_until);
    return out;
}

std::vector<MapNote> lane_notes(const std::vector<model::AutomationPoint>& points) {
    std::vector<MapNote> out;
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const auto &a = points[i], &b = points[i + 1];
        if (b.at <= a.at || a.value != b.value || double(a.value) < kLowestHz) continue;
        MapNote n;
        n.start = a.at;
        n.end = b.at;
        n.hz = double(a.value);
        out.push_back(n);
    }
    return out;
}

RootSlot read_slot(const model::Snapshot& session, model::Id track, model::Id insert) {
    RootSlot s;
    s.track = track;
    s.insert = insert;
    if (insert == 0 || !session.edit) return s;
    for (const auto& t : session.edit->tracks) {
        if (t->id != track) continue;
        const auto it = std::find_if(t->inserts.begin(), t->inserts.end(),
                                     [insert](const model::Insert& i) { return i.id == insert; });
        if (it == t->inserts.end()) return s;
        s.problem = it->plugin.format == model::PluginFormat::Lv2 ? RootSlot::Problem::None : RootSlot::Problem::NotLv2;
        for (const auto& lane : t->automation)
            if (lane->param == model::AutomationParam::Plugin && lane->insert == insert && lane->key == kNoteKey)
                s.points = lane->points;
        for (const model::TrackMix& m : session.mix.tracks)
            if (m.track == track)
                s.automation_plays = m.automation != model::AutomationMode::Off &&
                                     m.automation != model::AutomationMode::Write;
        return s;
    }
    s.problem = RootSlot::Problem::NotATrack;
    return s;
}

const char* problem_text(RootSlot::Problem p) {
    switch (p) {
        case RootSlot::Problem::None: return "";
        case RootSlot::Problem::NoInsert: return "The plug-in is no longer in this slot.";
        case RootSlot::Problem::NotATrack:
            return "A note map plays on a track, not on a bus or the Master: insert AS Root on the guitar's track.";
        case RootSlot::Problem::NotLv2:
            return "This is the VST3 version. The note map needs the LV2 one: replace the plug-in with it.";
    }
    return "";
}

bool make_lane_edit(const RootSlot& slot, const RootMap& map, model::EditAutomation& out, std::string& why) {
    if (slot.problem != RootSlot::Problem::None) {
        why = problem_text(slot.problem);
        return false;
    }
    out = model::EditAutomation{};
    out.track = slot.track;
    out.param = model::AutomationParam::Plugin;
    out.from = 0;
    out.to = model::kMaxInteger;
    out.points = lane_points(map);
    out.insert = slot.insert;
    out.key = kNoteKey;
    if (out.points.size() > model::kMaxAutomationPoints) {
        why = "The map has more notes than one automation lane holds. Delete or mute some.";
        return false;
    }
    return true;
}

}  // namespace sonora::ui_root_notes
