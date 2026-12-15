// SPDX-License-Identifier: GPL-3.0-or-later
// The staged-command tests' rig (ADR-0380 E2): a session of audio tracks
// with one long region each, the command built on it by agent_cmd_ops(),
// and the built operations applied one by one as AgentSession stages them.
#pragma once

#include <cstdio>
#include <string>
#include <vector>

#include "agent_cmd.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"

inline int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;

namespace cmd_rig {

constexpr model::Frames kRegionLength = 480000;   // 10 s at 48 kHz

inline bool mentions(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

inline bool apply(model::Snapshot& s, const model::Operation& op) {
    model::Snapshot next;
    std::string why;
    if (!model::apply(s, op, next, why)) {
        std::fprintf(stderr, "apply %s: %s\n", model::operation_name(op), why.c_str());
        return false;
    }
    s = std::move(next);
    return true;
}

// `tracks` mono audio tracks "T1".."Tn", each with one region over
// [0, kRegionLength) of its own source.
inline model::Snapshot session(int tracks) {
    model::Snapshot s = model::new_session(model::SessionSettings{});
    for (int i = 0; i < tracks; ++i) {
        model::Id next = s.next_id;
        model::AddTrack t;
        t.track = next++;
        t.playlist = next++;
        t.name = "T" + std::to_string(i + 1);
        t.playlist_name = t.name + ".01";
        t.mix.input = {0};
        model::AddSource src;
        src.source.id = next++;
        src.source.path = "Audio Files/" + t.name + ".wav";
        src.source.length = kRegionLength;
        model::PlaceRegion place;
        place.playlist = t.playlist;
        place.region.id = next++;
        place.region.name = t.name;
        place.region.length = kRegionLength;
        place.region.channels = {model::SourceRef{src.source.id, 0}};
        place.split_right_id = next++;
        apply(s, model::Operation(std::move(t)));
        apply(s, model::Operation(std::move(src)));
        apply(s, model::Operation(std::move(place)));
    }
    return s;
}

// The command built and staged: true when every operation applied.
inline bool run(model::Snapshot& s, const char* id, const std::string& argument, int32_t target,
                std::string& why, std::size_t* count = nullptr) {
    api::AgentCommand c;
    c.tool = id;
    c.command = id;
    c.argument = argument;
    c.target = target;
    AgentStagedOps out;
    if (!agent_cmd_ops(c, s, out, why)) return false;
    if (count != nullptr) *count = out.ops.size();
    for (const model::Operation& op : out.ops) {
        if (!apply(s, op)) return false;
    }
    return true;
}

inline const model::TrackEdit& track(const model::Snapshot& s, std::size_t i) {
    return *s.edit->tracks[i];
}

inline const model::Playlist& active(const model::Snapshot& s, std::size_t i) {
    return *agent_cmd_active_playlist(track(s, i));
}

inline std::string trk(const model::Snapshot& s, std::size_t i) {
    return "trk:" + std::to_string(track(s, i).id);
}

inline std::string rgn(const model::Snapshot& s, std::size_t i, std::size_t r = 0) {
    return "rgn:" + std::to_string(active(s, i).regions[r].id);
}

}  // namespace cmd_rig
