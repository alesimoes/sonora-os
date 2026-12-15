// SPDX-License-Identifier: GPL-3.0-or-later
//
// Plan slice E2a: the track and playlist commands as the operations
// ui/qt's track menu sends (session_model_commands_track.cpp), on tracks
// the agent names. VCAs, folders, groups and markers are in
// agent_cmd_structure.cpp; both tables are agent_track_cmds().
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "agent_cmd.h"

namespace sonora {

namespace {

constexpr long kMaxNewTracks = 64;

bool new_tracks(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    double count = 1.0, channels = 1.0;
    if (in.args.has("count") && !in.args.number("count", count, why)) return false;
    if (in.args.has("channels") && !in.args.number("channels", channels, why)) return false;
    if (count < 1.0 || count > kMaxNewTracks || count != static_cast<long>(count)) {
        why = agent_cmd_refusal("count is 1 to " + std::to_string(kMaxNewTracks));
        return false;
    }
    if (channels != 1.0 && channels != 2.0) {
        why = agent_cmd_refusal("channels is 1 (mono) or 2 (stereo)");
        return false;
    }
    const std::string base = in.args.has("name") ? in.args.text("name") : "Audio";
    const long n = static_cast<long>(count);
    model::Id next = in.staged.next_id;
    for (long i = 0; i < n; ++i) {
        model::AddTrack t;
        t.track = next++;
        t.playlist = next++;
        t.name = n == 1 && in.args.has("name") ? base : base + " " + std::to_string(i + 1);
        t.playlist_name = t.name + ".01";
        t.channels = static_cast<std::uint16_t>(channels);
        t.mix.input.clear();
        for (std::uint16_t c = 0; c < t.channels; ++c) t.mix.input.push_back(c);
        out.ops.emplace_back(std::move(t));
    }
    return true;
}

bool delete_tracks(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<const model::TrackEdit*> tracks;
    if (!agent_cmd_tracks(in, tracks, why)) return false;
    for (const model::TrackEdit* t : tracks) out.ops.emplace_back(model::RemoveTrack{t->id});
    return true;
}

bool duplicate_tracks(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<const model::TrackEdit*> tracks;
    if (!agent_cmd_tracks(in, tracks, why)) return false;
    model::Id next = in.staged.next_id;
    for (const model::TrackEdit* t : tracks) {
        model::DuplicateTrack d;
        d.source = t->id;
        d.track = next;
        d.name = model::duplicate_track_name(in.staged, t->id);
        next += static_cast<model::Id>(model::duplicate_track_ids(in.staged, d));
        out.ops.emplace_back(std::move(d));
    }
    return true;
}

// One row up or down, as the interface's Move Up / Move Down.
bool move_track(const AgentCmdInput& in, int delta, AgentStagedOps& out, std::string& why) {
    const model::TrackEdit* t = nullptr;
    if (!agent_cmd_track(in, t, why)) return false;
    std::vector<model::Id> order = model::track_order(*in.staged.edit);
    const auto at = std::find(order.begin(), order.end(), t->id);
    const long i = static_cast<long>(at - order.begin());
    const long j = i + delta;
    if (j < 0 || j >= static_cast<long>(order.size())) {
        why = agent_cmd_refusal(t->name + " is already the " + (delta < 0 ? "first" : "last") +
                                " track");
        return false;
    }
    std::swap(order[static_cast<std::size_t>(i)], order[static_cast<std::size_t>(j)]);
    out.ops.emplace_back(model::ReorderTracks{std::move(order)});
    return true;
}

bool move_up(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return move_track(in, -1, out, why);
}

bool move_down(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return move_track(in, 1, out, why);
}

bool rename_track(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::TrackEdit* t = nullptr;
    if (!agent_cmd_track(in, t, why)) return false;
    if (in.args.text("name").empty()) {
        why = agent_cmd_refusal("name the track: name=Lead Vox");
        return false;
    }
    out.ops.emplace_back(model::SetTrackName{t->id, in.args.text("name")});
    return true;
}

// The palette as the operator numbers it, 1 to kColours.
bool palette(const AgentCmdInput& in, std::uint8_t& colour, std::string& why) {
    double c = 0.0;
    if (!in.args.number("colour", c, why) || c < 1.0 || c > model::kColours ||
        c != static_cast<int>(c)) {
        why = agent_cmd_refusal("colour is a palette number, 1 to " +
                                std::to_string(model::kColours));
        return false;
    }
    colour = static_cast<std::uint8_t>(c - 1.0);
    return true;
}

bool colour_tracks(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<const model::TrackEdit*> tracks;
    std::uint8_t colour = 0;
    if (!agent_cmd_tracks(in, tracks, why) || !palette(in, colour, why)) return false;
    for (const model::TrackEdit* t : tracks) out.ops.emplace_back(model::SetTrackColour{t->id, colour});
    return true;
}

// The strip toggles the interface sends as a whole SetMix.
template <typename Change>
bool toggle_mix(const AgentCmdInput& in, AgentStagedOps& out, std::string& why, Change change) {
    std::vector<const model::TrackEdit*> tracks;
    if (!agent_cmd_tracks(in, tracks, why)) return false;
    for (const model::TrackEdit* t : tracks) {
        const model::TrackMix* m = in.staged.mix.find(t->id);
        if (m == nullptr) {
            why = t->name + " has no mix settings";
            return false;
        }
        model::TrackMix next = *m;
        change(next);
        out.ops.emplace_back(model::SetMix{std::move(next)});
    }
    return true;
}

bool toggle_hpf(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return toggle_mix(in, out, why, [](model::TrackMix& m) { m.filters.hp.enabled = !m.filters.hp.enabled; });
}

bool toggle_lpf(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return toggle_mix(in, out, why, [](model::TrackMix& m) { m.filters.lp.enabled = !m.filters.lp.enabled; });
}

bool toggle_record_safe(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return toggle_mix(in, out, why, [](model::TrackMix& m) { m.record_safe = !m.record_safe; });
}

bool toggle_track_punch(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return toggle_mix(in, out, why, [](model::TrackMix& m) { m.track_punch = !m.track_punch; });
}

// The catalogue's cycle: Off, Read, Touch, Latch, Write, then Off again;
// a Trim mode steps back to Off as Write does.
bool step_automation_mode(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    return toggle_mix(in, out, why, [](model::TrackMix& m) {
        using M = model::AutomationMode;
        switch (m.automation) {
            case M::Off: m.automation = M::Read; break;
            case M::Read: m.automation = M::Touch; break;
            case M::Touch: m.automation = M::Latch; break;
            case M::Latch: m.automation = M::Write; break;
            default: m.automation = M::Off; break;
        }
    });
}

// --- playlists (ADR-0026) ---

bool new_playlist(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::TrackEdit* t = nullptr;
    if (!agent_cmd_track(in, t, why)) return false;
    model::AddPlaylist p;
    p.track = t->id;
    p.playlist = in.staged.next_id;
    p.name = in.args.has("name") ? in.args.text("name") : model::next_playlist_name(in.staged, t->id);
    out.ops.emplace_back(std::move(p));
    out.ops.emplace_back(model::SetActivePlaylist{t->id, in.staged.next_id});
    return true;
}

bool duplicate_playlist(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::TrackEdit* t = nullptr;
    if (!agent_cmd_track(in, t, why)) return false;
    model::DuplicatePlaylist d;
    d.track = t->id;
    d.source = t->active_playlist;
    d.playlist = in.staged.next_id;
    d.name = in.args.has("name") ? in.args.text("name") : model::next_playlist_name(in.staged, t->id);
    out.ops.emplace_back(std::move(d));
    out.ops.emplace_back(model::SetActivePlaylist{t->id, in.staged.next_id});
    return true;
}

const model::Playlist* playlist_named(const model::TrackEdit& t, const std::string& name) {
    for (const auto& p : t.playlists) {
        if (p->name == name) return p.get();
    }
    return nullptr;
}

bool choose_playlist(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::TrackEdit* t = nullptr;
    if (!agent_cmd_track(in, t, why)) return false;
    const model::Playlist* p = playlist_named(*t, in.args.text("name"));
    if (p == nullptr) {
        why = agent_cmd_refusal(t->name + " has no playlist named \"" + in.args.text("name") + "\"");
        return false;
    }
    if (p->id != t->active_playlist) out.ops.emplace_back(model::SetActivePlaylist{t->id, p->id});
    return true;
}

bool rename_playlist(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    const model::TrackEdit* t = nullptr;
    if (!agent_cmd_track(in, t, why)) return false;
    const std::string name = in.args.text("name");
    if (name.empty() || model::playlist_name_taken(in.staged, name, t->active_playlist)) {
        why = agent_cmd_refusal(name.empty() ? "name the playlist: name=Vox.take3"
                                             : "a playlist is already named \"" + name + "\"");
        return false;
    }
    out.ops.emplace_back(model::SetPlaylistName{t->id, t->active_playlist, name});
    return true;
}

bool delete_unused_playlists(const AgentCmdInput& in, AgentStagedOps& out, std::string& why) {
    std::vector<const model::TrackEdit*> tracks;
    if (!agent_cmd_tracks(in, tracks, why)) return false;
    for (const model::TrackEdit* t : tracks) {
        for (const auto& p : t->playlists) {
            if (p->id != t->active_playlist) out.ops.emplace_back(model::RemovePlaylist{t->id, p->id});
        }
    }
    return true;
}

}  // namespace

std::vector<AgentCmdEntry> agent_structure_cmds();

const std::vector<AgentCmdEntry>& agent_track_cmds() {
    static const std::vector<AgentCmdEntry> table = [] {
        std::vector<AgentCmdEntry> t = {
            {"track.new", new_tracks},
            {"track.delete", delete_tracks},
            {"track.duplicate", duplicate_tracks},
            {"track.move_up", move_up},
            {"track.move_down", move_down},
            {"track.rename", rename_track},
            {"track.colour", colour_tracks, "colour"},
            {"track.hpf.toggle", toggle_hpf},
            {"track.lpf.toggle", toggle_lpf},
            {"track.toggle_record_safe", toggle_record_safe},
            {"track.toggle_track_punch", toggle_track_punch},
            {"track.step_automation_mode", step_automation_mode},
            {"track.playlist_new", new_playlist},
            {"track.playlist_duplicate", duplicate_playlist},
            {"track.playlist_choose", choose_playlist},
            {"track.playlist_rename", rename_playlist},
            {"track.playlist_delete_unused", delete_unused_playlists},
        };
        for (const AgentCmdEntry& e : agent_structure_cmds()) t.push_back(e);
        return t;
    }();
    return table;
}

}  // namespace sonora
