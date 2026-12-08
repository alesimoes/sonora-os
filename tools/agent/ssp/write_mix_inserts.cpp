// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdint>
#include <utility>

#include "write_mix_ops.h"

namespace sonora::agent::ssp {
namespace {

using namespace mix_detail;

struct Found {
    const model::Insert* insert = nullptr;
    model::Id owner = 0;   // a track, a bus, or kMasterOutput
};

const std::vector<model::Insert>* chain_of(const model::Snapshot& s, model::Id owner,
                                           bool master) {
    if (master) return &s.edit->master_inserts;
    for (const auto& t : s.edit->tracks)
        if (t->id == owner) return &t->inserts;
    const model::Bus* b = find_bus(s, owner);
    return b ? &b->inserts : nullptr;
}

// "ins:12/2" or "ins:master/0", as the session read names an insert.
bool insert_arg(const PlanInput& in, Found& out, std::string& why) {
    const std::string t = text_of(in.args, "insert");
    const std::size_t slash = t.find('/');
    why = "insert \"" + t + "\" is not an insert of this session; read it from ssp://mixer";
    if (t.compare(0, 4, "ins:") != 0 || slash == std::string::npos || slash <= 4) return false;
    const std::string owner = t.substr(4, slash - 4);
    const bool master = owner == "master";
    model::Id id = model::kMasterOutput;
    model::Id slot = 0;
    if (!master && !parse_object_id("o:" + owner, "o", id)) return false;
    const std::string slot_text = t.substr(slash + 1);
    // parse_object_id refuses 0, which is a slot: one digit is checked here.
    if (slot_text.size() != 1 || slot_text[0] < '0' || slot_text[0] > '9') return false;
    slot = static_cast<model::Id>(slot_text[0] - '0');
    const std::vector<model::Insert>* chain = chain_of(in.session, id, master);
    if (!chain) return false;
    for (const model::Insert& i : *chain) {
        if (i.slot != slot) continue;
        out.insert = &i;
        out.owner = id;
        why.clear();
        return true;
    }
    return false;
}

TrackPlan one(model::Operation op) {
    TrackPlan p;
    p.ops.push_back(std::move(op));
    return p;
}

bool flag_arg(const PlanInput& in, const char* key, bool& out) {
    const json::Value* v = in.args.find(key);
    if (!v || !v->is_bool()) return false;
    out = v->as_bool();
    return true;
}

}  // namespace

TrackPlan plan_insert_move(const PlanInput& in) {
    Found f;
    std::string why;
    if (!insert_arg(in, f, why)) return refuse(why);
    model::MoveInsert op;
    op.insert = f.insert->id;
    op.to_track = f.owner;
    const std::string strip = text_of(in.args, "strip");
    if (!strip.empty() && !strip_of(in.session, strip, true, op.to_track, why)) return refuse(why);
    std::int64_t slot = 0;
    const json::Value* s = in.args.find("slot");
    if (!s || !s->to_int64(slot) || slot < 0 || slot >= model::kInsertSlots)
        return refuse("slot is 0 to 9");
    op.to_slot = static_cast<std::uint8_t>(slot);
    return one(model::Operation(op));
}

TrackPlan plan_insert_bypass(const PlanInput& in) {
    Found f;
    std::string why;
    if (!insert_arg(in, f, why)) return refuse(why);
    model::SetInsertBypass op;
    op.insert = f.insert->id;
    if (!flag_arg(in, "bypass", op.bypass)) return refuse("bypass is true or false");
    return one(model::Operation(op));
}

TrackPlan plan_insert_active(const PlanInput& in) {
    Found f;
    std::string why;
    if (!insert_arg(in, f, why)) return refuse(why);
    model::SetInsertActive op;
    op.insert = f.insert->id;
    if (!flag_arg(in, "active", op.active)) return refuse("active is true or false");
    return one(model::Operation(op));
}

TrackPlan plan_insert_remove(const PlanInput& in) {
    Found f;
    std::string why;
    if (!insert_arg(in, f, why)) return refuse(why);
    return one(model::Operation(model::RemoveInsert{f.insert->id}));
}

TrackPlan plan_insert_key(const PlanInput& in) {
    Found f;
    std::string why;
    if (!insert_arg(in, f, why)) return refuse(why);
    model::SetInsertKey op;
    if (!strip_of(in.session, text_of(in.args, "strip"), false, op.track, why)) return refuse(why);
    if (op.track != f.owner) return refuse("the insert is not on " + text_of(in.args, "strip"));
    op.insert = f.insert->id;
    const std::string key = text_of(in.args, "key_bus");
    if (!key.empty() && (!parse_object_id(key, "bus", op.key_bus) || !find_bus(in.session, op.key_bus)))
        return refuse("key_bus \"" + key + "\" is not a bus of this session");
    return one(model::Operation(op));
}

// The values given replace those keys and keep the rest: the model's op
// replaces the whole list. Engineering units are the LV2 plain value; a
// VST3 parameter is normalised in the model and its descriptor's range is
// the engine's, so it is refused here rather than written wrong.
TrackPlan plan_insert_set_params(const PlanInput& in) {
    Found f;
    std::string why;
    if (!insert_arg(in, f, why)) return refuse(why);
    if (f.insert->plugin.format != model::PluginFormat::Lv2)
        return refuse("insert.set_params takes LV2 inserts only; a VST3 parameter's units are not "
                      "known to the tool server");
    model::SetInsertParams op;
    op.insert = f.insert->id;
    if (const model::InsertMix* now = in.session.mix.find_insert(op.insert)) op.params = now->params;
    const json::Value* params = in.args.find("params");
    if (!params || params->items().empty()) return refuse("params takes at least one value");
    for (const json::Value& p : params->items()) {
        const json::Value* id = p.find("id");
        const json::Value* value = p.find("value");
        double v = 0;
        if (!id || !id->is_string() || !value || !value->to_double(v))
            return refuse("each param is {\"id\": <the param id>, \"value\": <number>}");
        model::ParamValue pv{id->text(), static_cast<float>(v)};
        bool replaced = false;
        for (model::ParamValue& have : op.params) {
            if (have.key != pv.key) continue;
            have.value = pv.value;
            replaced = true;
        }
        if (!replaced) op.params.push_back(std::move(pv));
    }
    return one(model::Operation(std::move(op)));
}

}  // namespace sonora::agent::ssp
