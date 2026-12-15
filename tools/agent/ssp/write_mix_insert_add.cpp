// SPDX-License-Identifier: GPL-3.0-or-later
//
// insert.add, insert.replace and insert.state (ADR-0380 slice T1): a plug-in
// named by the URI the catalogue and the session read give it, so an agent
// that read ssp://mixer or plugin.rescan's list can add one without an id
// the engine never issued. Whether the plug-in is installed, and its
// parameter limits, are the engine's AgentSession checks (check_params).
#include <cctype>
#include <cstdint>
#include <utility>

#include "write_mix_ops.h"

namespace sonora::agent::ssp {
namespace {

using namespace mix_detail;

TrackPlan one(model::Operation op) {
    TrackPlan p;
    p.ops.push_back(std::move(op));
    return p;
}

bool hex32(const std::string& s) {
    if (s.size() != 32) return false;
    for (const char c : s)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

// "vst3:" and 32 hex digits is a VST3 class id, upper case as the model
// keeps it; any other URI with a scheme is LV2's. The display name is the
// caller's or the URI's last part.
bool plugin_of(const PlanInput& in, model::PluginRef& out, std::string& why) {
    const std::string uri = text_of(in.args, "uri");
    const bool space = uri.find_first_of(" \t\r\n") != std::string::npos;
    if (uri.compare(0, 5, "vst3:") == 0) {
        std::string id = uri.substr(5);
        if (!hex32(id)) {
            why = "uri \"" + uri + "\": a VST3 plug-in is vst3: and its class id's 32 hex digits";
            return false;
        }
        for (char& c : id) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        out.format = model::PluginFormat::Vst3;
        out.id = id;
    } else if (uri.find(':') != std::string::npos && !space && uri.front() != ':') {
        out.format = model::PluginFormat::Lv2;
        out.id = uri;
    } else {
        why = "uri \"" + uri + "\" is not a plug-in URI; read it from the mixer or plugin.rescan";
        return false;
    }
    out.name = text_of(in.args, "name");
    if (out.name.empty()) {
        const std::size_t cut = uri.find_last_of("/#:");
        out.name = cut == std::string::npos ? uri : uri.substr(cut + 1);
        if (out.name.empty()) out.name = uri;
    }
    return true;
}

// Optional starting values, {"id", "value"} each, as insert.set_params.
bool params_of(const PlanInput& in, std::vector<model::ParamValue>& out, std::string& why) {
    const json::Value* params = in.args.find("params");
    if (!params) return true;
    for (const json::Value& p : params->items()) {
        const json::Value* id = p.find("id");
        const json::Value* value = p.find("value");
        double v = 0;
        if (!id || !id->is_string() || !value || !value->to_double(v)) {
            why = "each param is {\"id\": <the param id>, \"value\": <number>}";
            return false;
        }
        out.push_back(model::ParamValue{id->text(), static_cast<float>(v)});
    }
    return true;
}

}  // namespace

TrackPlan plan_insert_add(const PlanInput& in) {
    model::AddInsert op;
    std::string why;
    const std::string strip = text_of(in.args, "strip");
    if (!strip_of(in.session, strip, true, op.track, why)) return refuse(why);
    std::int64_t slot = 0;
    const json::Value* s = in.args.find("slot");
    if (!s || !s->to_int64(slot) || slot < 0 || slot >= model::kInsertSlots)
        return refuse("slot is 0 to 9");
    op.slot = static_cast<std::uint8_t>(slot);
    const std::vector<model::Insert>* chain =
        chain_of(in.session, op.track, op.track == model::kMasterOutput);
    if (!chain) return refuse("\"" + strip + "\" takes no inserts");
    for (const model::Insert& i : *chain) {
        if (i.slot == op.slot)
            return refuse("slot " + std::to_string(slot) + " of " + strip +
                          " holds an insert; insert.replace or insert.move it");
    }
    if (!plugin_of(in, op.plugin, why) || !params_of(in, op.params, why)) return refuse(why);
    op.insert = in.next_id;
    return one(model::Operation(std::move(op)));
}

TrackPlan plan_insert_replace(const PlanInput& in) {
    Found f;
    std::string why;
    if (!insert_arg(in, f, why)) return refuse(why);
    model::ReplaceInsert op;
    op.insert = f.insert->id;
    op.replacement = in.next_id;
    if (!plugin_of(in, op.plugin, why) || !params_of(in, op.params, why)) return refuse(why);
    return one(model::Operation(std::move(op)));
}

// The state is another insert's, so it is one the engine already holds;
// absent, the plug-in's defaults.
TrackPlan plan_insert_state(const PlanInput& in) {
    Found f;
    std::string why;
    if (!insert_arg(in, f, why)) return refuse(why);
    model::SetInsertState op;
    op.insert = f.insert->id;
    const std::string from = text_of(in.args, "state");
    if (!from.empty()) {
        json::Value other = json::Value::object();
        other.set("insert", json::Value::string(from));
        const PlanInput source{in.session, other, in.next_id};
        Found g;
        if (!insert_arg(source, g, why)) return refuse("state: " + why);
        if (!(g.insert->plugin.format == f.insert->plugin.format &&
              g.insert->plugin.id == f.insert->plugin.id))
            return refuse("state: " + from + " is another plug-in");
        const model::InsertMix* m = in.session.mix.find_insert(g.insert->id);
        if (!m || !m->state) return refuse("state: " + from + " holds no saved state");
        op.state = m->state;
    }
    return one(model::Operation(std::move(op)));
}

}  // namespace sonora::agent::ssp
