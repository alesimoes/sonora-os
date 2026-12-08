// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_mix_ops.h"

#include <cstdint>
#include <utility>

namespace sonora::agent::ssp {

namespace mix_detail {

TrackPlan refuse(std::string why) {
    TrackPlan p;
    p.refusal = std::move(why);
    return p;
}

std::string text_of(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

const model::Bus* find_bus(const model::Snapshot& s, model::Id id) {
    for (const model::Bus& b : s.edit->buses)
        if (b.id == id) return &b;
    return nullptr;
}

bool strip_of(const model::Snapshot& s, const std::string& text, bool master_ok, model::Id& id,
              std::string& why) {
    if (master_ok && text == "master") {
        id = model::kMasterOutput;
        return true;
    }
    if (parse_object_id(text, "trk", id)) {
        for (const auto& t : s.edit->tracks)
            if (t->id == id) return true;
    } else if (parse_object_id(text, "bus", id) && find_bus(s, id)) {
        return true;
    }
    why = "\"" + text + "\" is not a strip of this session; read it from ssp://mixer";
    return false;
}

}  // namespace mix_detail

namespace {

using namespace mix_detail;

// Optional fields: false and untouched when absent.
bool number(const json::Value& a, const char* key, float& out) {
    const json::Value* v = a.find(key);
    double d = 0;
    if (!v || !v->to_double(d)) return false;
    out = static_cast<float>(d);
    return true;
}

bool flag(const json::Value& a, const char* key, bool& out) {
    const json::Value* v = a.find(key);
    if (!v || !v->is_bool()) return false;
    out = v->as_bool();
    return true;
}

bool integer(const json::Value& a, const char* key, std::int64_t& out) {
    const json::Value* v = a.find(key);
    return v && v->to_int64(out);
}

bool bus_arg(const PlanInput& in, const char* key, model::Id& id, std::string& why) {
    const std::string t = text_of(in.args, key);
    if (parse_object_id(t, "bus", id) && find_bus(in.session, id)) return true;
    why = std::string(key) + " \"" + t + "\" is not a bus of this session";
    return false;
}

// The strip a send sits on, with the send.
const model::Send* find_send(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks)
        for (const model::Send& x : t->sends)
            if (x.id == id) return &x;
    for (const model::Bus& b : s.edit->buses)
        for (const model::Send& x : b.sends)
            if (x.id == id) return &x;
    return nullptr;
}

const std::vector<model::Send>* sends_of(const model::Snapshot& s, model::Id strip) {
    for (const auto& t : s.edit->tracks)
        if (t->id == strip) return &t->sends;
    const model::Bus* b = find_bus(s, strip);
    return b ? &b->sends : nullptr;
}

bool send_arg(const PlanInput& in, model::Id& id, std::string& why) {
    const std::string t = text_of(in.args, "send");
    if (parse_object_id(t, "snd", id) && find_send(in.session, id)) return true;
    why = "send \"" + t + "\" is not a send of this session; read it from ssp://mixer";
    return false;
}

}  // namespace

TrackPlan plan_strip_set(const PlanInput& in) {
    model::Id id = 0;
    const std::string strip = text_of(in.args, "strip");
    if (parse_object_id(strip, "bus", id)) return refuse("a bus return's fader is bus.set");
    if (!parse_object_id(strip, "trk", id))
        return refuse("strip \"" + strip + "\" is not a track; read it from ssp://mixer");
    const model::TrackMix* now = in.session.mix.find(id);
    if (!now) return refuse(strip + " is not a track of this session");
    model::SetMix op{*now};
    int given = number(in.args, "gain_db", op.mix.gain_db);
    given += number(in.args, "pan", op.mix.pan);
    given += flag(in.args, "mute", op.mix.mute);
    given += flag(in.args, "solo", op.mix.solo);
    if (given == 0) return refuse("strip.set changes nothing: give gain_db, pan, mute or solo");
    TrackPlan p;
    p.ops.emplace_back(std::move(op));
    return p;
}

TrackPlan plan_bus_add(const PlanInput& in) {
    model::AddBus op;
    op.bus = in.next_id;
    op.name = text_of(in.args, "name");
    number(in.args, "gain_db", op.mix.gain_db);
    TrackPlan p;
    p.ops.emplace_back(std::move(op));
    return p;
}

TrackPlan plan_bus_set(const PlanInput& in) {
    model::Id id = 0;
    std::string why;
    if (!bus_arg(in, "bus", id, why)) return refuse(why);
    TrackPlan p;
    model::BusMix mix;
    if (const model::BusMix* now = in.session.mix.find_bus(id)) mix = *now;
    mix.bus = id;
    int moved = number(in.args, "gain_db", mix.gain_db);
    moved += number(in.args, "pan", mix.pan);
    moved += flag(in.args, "mute", mix.mute);
    moved += flag(in.args, "solo", mix.solo);
    if (moved > 0) p.ops.emplace_back(model::SetBusMix{mix});
    const std::string name = text_of(in.args, "name");
    if (!name.empty()) {
        // The path's channels stay as they are: only the name changes.
        const model::Bus* b = find_bus(in.session, id);
        model::SetBusPath path;
        path.bus = id;
        path.name = name;
        path.first = b->hardware;
        path.width = b->hardware_width;
        p.ops.emplace_back(std::move(path));
    }
    if (p.ops.empty()) return refuse("bus.set changes nothing: give gain_db, pan, mute, solo or name");
    return p;
}

TrackPlan plan_bus_remove(const PlanInput& in) {
    model::Id id = 0;
    std::string why;
    if (!bus_arg(in, "bus", id, why)) return refuse(why);
    TrackPlan p;
    p.ops.emplace_back(model::RemoveBus{id});
    return p;
}

TrackPlan plan_send_add(const PlanInput& in) {
    model::AddSend op;
    std::string why;
    if (!strip_of(in.session, text_of(in.args, "strip"), false, op.strip, why)) return refuse(why);
    if (!bus_arg(in, "bus", op.bus, why)) return refuse(why);
    const std::vector<model::Send>* sends = sends_of(in.session, op.strip);
    std::uint8_t slot = 0;
    for (; slot < model::kSendSlots; ++slot) {
        bool taken = false;
        for (const model::Send& s : *sends) taken = taken || s.slot == slot;
        if (!taken) break;
    }
    if (slot == model::kSendSlots) return refuse("every send slot of the strip is taken");
    op.send = in.next_id;
    op.slot = slot;
    number(in.args, "level_db", op.mix.level_db);
    flag(in.args, "pre", op.mix.pre);
    TrackPlan p;
    p.ops.emplace_back(std::move(op));
    return p;
}

TrackPlan plan_send_set(const PlanInput& in) {
    model::Id id = 0;
    std::string why;
    if (!send_arg(in, id, why)) return refuse(why);
    model::SendMix mix;
    if (const model::SendMix* now = in.session.mix.find_send(id)) mix = *now;
    mix.send = id;
    float pan = mix.pan;
    const bool panned = number(in.args, "pan", pan);
    int given = panned;
    given += number(in.args, "level_db", mix.level_db);
    given += flag(in.args, "mute", mix.mute);
    if (given == 0) return refuse("send.set changes nothing: give level_db, pan or mute");
    // A pan asked for is heard: the send stops following its strip's pan.
    if (panned) {
        mix.pan = pan;
        mix.follow_pan = false;
    }
    TrackPlan p;
    p.ops.emplace_back(model::SetSendMix{mix});
    return p;
}

TrackPlan plan_send_remove(const PlanInput& in) {
    model::Id id = 0;
    std::string why;
    if (!send_arg(in, id, why)) return refuse(why);
    TrackPlan p;
    p.ops.emplace_back(model::RemoveSend{id});
    return p;
}

TrackPlan plan_route_set_output(const PlanInput& in) {
    model::SetOutput op;
    std::string why;
    if (!strip_of(in.session, text_of(in.args, "strip"), false, op.strip, why)) return refuse(why);
    if (text_of(in.args, "output") == "master") {
        op.output = model::kMasterOutput;
    } else if (!bus_arg(in, "output", op.output, why)) {
        return refuse(why + " (the Master is \"master\")");
    }
    TrackPlan p;
    p.ops.emplace_back(std::move(op));
    return p;
}

TrackPlan plan_route_set_hardware(const PlanInput& in) {
    model::RouteToHardware op;
    std::string why;
    if (!strip_of(in.session, text_of(in.args, "strip"), false, op.strip, why)) return refuse(why);
    std::int64_t first = 0, width = 2;
    // Counted from 1 in the tool, from 0 in the model; absent: the Master.
    if (integer(in.args, "first", first)) op.first = static_cast<std::uint16_t>(first - 1);
    integer(in.args, "width", width);
    op.width = static_cast<std::uint8_t>(width);
    TrackPlan p;
    p.ops.emplace_back(std::move(op));
    return p;
}

TrackPlan plan_monitor_set(const PlanInput& in) {
    model::SetMonitorBus op{in.session.mix.bus};
    const json::Value* outs = in.args.find("outputs");
    if (!outs || outs->items().size() != 2) return refuse("outputs takes two output numbers");
    for (std::size_t i = 0; i < 2; ++i) {
        std::int64_t n = 0;
        if (!outs->items()[i].to_int64(n) || n < 1)
            return refuse("outputs takes two output numbers, counted from 1");
        op.bus.outputs[i] = static_cast<std::uint16_t>(n - 1);
    }
    number(in.args, "gain_db", op.bus.gain_db);
    number(in.args, "pan_law_db", op.bus.pan_law_db);
    TrackPlan p;
    p.ops.emplace_back(std::move(op));
    return p;
}

}  // namespace sonora::agent::ssp
