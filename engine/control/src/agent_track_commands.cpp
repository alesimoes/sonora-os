// SPDX-License-Identifier: GPL-3.0-or-later
#include "agent_track_commands.h"

#include "sonora/api/agent_control.h"
#include "sonora/api/messages.h"
#include "sonora/api/wire.h"
#include "sonora/model/op_codec.h"

namespace sonora {

namespace {

bool mix_at(const model::Snapshot& s, int32_t index, const model::TrackEdit*& track,
            model::TrackMix& mix, std::string& why) {
    if (index < 0 || static_cast<std::size_t>(index) >= s.edit->tracks.size()) {
        why = index < 0 ? std::string(api::kAgentPolicy) + ": no track given"
                        : "there is no track " + std::to_string(index + 1);
        return false;
    }
    track = s.edit->tracks[static_cast<std::size_t>(index)].get();
    const model::TrackMix* m = s.mix.find(track->id);
    if (m == nullptr) {
        why = track->name + " has no mix settings";
        return false;
    }
    mix = *m;
    return true;
}

}  // namespace

bool is_agent_track_mix_command(const std::string& id) {
    return id == "track.toggle_mute" || id == "track.toggle_solo" ||
           id == "track.toggle_input_monitor";
}

bool agent_track_mix_op(const std::string& id, int32_t target, const model::Snapshot& now,
                        model::Operation& out, std::string& why) {
    if (!is_agent_track_mix_command(id)) {
        why = std::string(api::kAgentPolicy) + ": " + id + " is not a track mix command";
        return false;
    }
    const model::TrackEdit* track = nullptr;
    model::TrackMix m;
    if (!mix_at(now, target, track, m, why)) return false;
    if (id == "track.toggle_mute") {
        m.mute = !m.mute;
    } else if (id == "track.toggle_solo") {
        m.solo = !m.solo;
    } else {
        if (track->kind != model::TrackKind::Audio) {
            why = track->name + " has no audio input to monitor";
            return false;
        }
        m.monitor = m.monitor == model::MonitorMode::Input ? model::MonitorMode::Auto
                                                           : model::MonitorMode::Input;
    }
    out = model::Operation(model::SetMix{m});
    return true;
}

bool agent_track_mix_request(const std::string& id, int32_t target, const model::Snapshot& now,
                             std::string& request, std::string& why) {
    model::Operation op{model::SetSettings{}};
    if (!agent_track_mix_op(id, target, now, op, why)) return false;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    if (!model::encode_operation(op, m.op, why)) return false;
    api::wire::encode(m, request);
    return true;
}

}  // namespace sonora
