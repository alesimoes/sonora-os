// SPDX-License-Identifier: GPL-3.0-or-later
#include "agent_session_state.h"

#include <cmath>
#include <cstdlib>
#include <vector>

#include "sonora/api/agent_control.h"
#include "sonora/api/messages.h"
#include "sonora/api/wire.h"
#include "sonora/model/key_follow.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_key.h"
#include "sonora/model/tempo_edit.h"

namespace sonora {

namespace {

using model::Frames;

const char* const kTempoUsage =
    "agent: tempo.edit takes \"<what>[@<from>[..<to>]]\" in frames: a tempo (96), a ramp "
    "(120>90@0..480000), a factor (x2@0..480000), a meter (3/4@960000) or remove@960000";

std::string strip(const std::string& s) {
    const auto b = s.find_first_not_of(' ');
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(' ') - b + 1);
}

// A number and nothing else, a trailing "bpm" allowed (as the interface's).
bool number_of(std::string s, double& out) {
    s = strip(s);
    if (s.size() >= 3 && s.compare(s.size() - 3, 3, "bpm") == 0) s.resize(s.size() - 3);
    s = strip(s);
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end != nullptr && *end == '\0' && std::isfinite(out);
}

bool frame_of(const std::string& s, Frames& out) {
    const std::string t = strip(s);
    if (t.empty() || t.find_first_not_of("0123456789") != std::string::npos || t.size() > 15) {
        return false;
    }
    out = std::strtoll(t.c_str(), nullptr, 10);
    return true;
}

struct Position {
    Frames from = 0;
    Frames to = 0;
    bool range = false;
};

bool position_of(const std::string& text, Position& out) {
    const std::size_t dots = text.find("..");
    if (dots == std::string::npos) return frame_of(text, out.from);
    out.range = true;
    return frame_of(text.substr(0, dots), out.from) && frame_of(text.substr(dots + 2), out.to) &&
           out.to > out.from;
}

bool remove_nearest(std::vector<model::TempoEntry>& map, std::uint32_t rate, Frames from,
                    std::string& why) {
    if (map.size() < 2) {
        why = "the session has one tempo and no change to remove";
        return false;
    }
    std::size_t nearest = 1;
    for (std::size_t i = 2; i < map.size(); ++i) {
        if (std::llabs(map[i].at - from) < std::llabs(map[nearest].at - from)) nearest = i;
    }
    return model::tempo_remove_at(map, rate, map[nearest].at, why);
}

bool ramp(const std::string& text, std::size_t gt, const Position& at, std::uint32_t rate,
          std::vector<model::TempoEntry>& map, std::string& why) {
    double a = 0.0, b = 0.0;
    const std::string head = strip(text.substr(0, gt));
    if (!(head.empty() || number_of(head, a)) || !number_of(text.substr(gt + 1), b) || !at.range) {
        why = kTempoUsage;
        return false;
    }
    const float from_bpm =
        head.empty() ? map[model::tempo_entry_in_force(map, at.from)].bpm : static_cast<float>(a);
    return model::tempo_ramp(map, rate, at.from, at.to, from_bpm, static_cast<float>(b), why);
}

bool meter(const std::string& text, std::size_t slash, const Position& at, std::uint32_t rate,
           std::vector<model::TempoEntry>& map, std::string& why) {
    double beats = 0.0, note = 0.0;
    if (!number_of(text.substr(0, slash), beats) || !number_of(text.substr(slash + 1), note) ||
        beats < 1 || note < 1 || beats != std::floor(beats) || note != std::floor(note)) {
        why = kTempoUsage;
        return false;
    }
    Frames placed = 0;
    return model::meter_set_near(map, rate, at.from, static_cast<std::uint32_t>(beats),
                                 static_cast<std::uint32_t>(note), placed, why);
}

bool tempo_map(const std::string& text, const Position& at, std::uint32_t rate,
               std::vector<model::TempoEntry>& map, std::string& why) {
    double a = 0.0;
    if (text == "remove") return remove_nearest(map, rate, at.from, why);
    if (number_of(text, a)) {
        return model::tempo_set_at(map, rate, at.from, static_cast<float>(a), why);
    }
    const std::size_t gt = text.find('>');
    if (gt != std::string::npos) return ramp(text, gt, at, rate, map, why);
    if (!text.empty() && (text[0] == 'x' || text[0] == '*') && number_of(text.substr(1), a)) {
        if (!at.range) {
            why = kTempoUsage;
            return false;
        }
        return model::tempo_scale(map, rate, at.from, at.to, a, why);
    }
    const std::size_t slash = text.find('/');
    if (slash != std::string::npos) return meter(text, slash, at, rate, map, why);
    why = kTempoUsage;
    return false;
}

bool tempo_op(const std::string& argument, const model::Snapshot& now, model::Operation& out,
              std::string& why) {
    std::string text = strip(argument);
    Position at;
    const std::size_t amp = text.find('@');
    if (amp != std::string::npos) {
        if (!position_of(text.substr(amp + 1), at)) {
            why = kTempoUsage;
            return false;
        }
        text = strip(text.substr(0, amp));
    }
    std::vector<model::TempoEntry> map = now.settings.tempo;
    if (map.empty()) {
        why = "the session has no tempo map";
        return false;
    }
    if (!tempo_map(text, at, now.settings.sample_rate, map, why)) return false;
    if (map == now.settings.tempo) {
        why = "the tempo map already is that";
        return false;
    }
    model::SetSettings op{now.settings};
    op.settings.tempo = std::move(map);
    out = model::Operation{std::move(op)};
    return true;
}

bool key_op(const std::string& argument, const model::Snapshot& now, model::Operation& out,
            std::string& why) {
    model::SessionKey key;
    if (!model::parse_session_key(argument, key, why)) return false;
    return model::session_key_operation(now, key, out, why);
}

}  // namespace

bool is_agent_session_state_command(const std::string& id) {
    return id == "tempo.edit" || id == "session.key";
}

bool agent_session_state_op(const std::string& id, const std::string& argument,
                            const model::Snapshot& now, model::Operation& out, std::string& why) {
    if (id == "tempo.edit") return tempo_op(argument, now, out, why);
    if (id == "session.key") return key_op(argument, now, out, why);
    why = std::string(api::kAgentPolicy) + ": " + id + " is not a session-state command";
    return false;
}

bool agent_session_state_request(const std::string& id, const std::string& argument,
                                 const model::Snapshot& now, std::string& request,
                                 std::string& why) {
    model::Operation op{model::SetSettings{}};
    if (!agent_session_state_op(id, argument, now, op, why)) return false;
    api::ModelRequest m;
    m.action = api::ModelAction::Apply;
    if (!model::encode_operation(op, m.op, why)) return false;
    api::wire::encode(m, request);
    return true;
}

}  // namespace sonora
