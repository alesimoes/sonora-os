// SPDX-License-Identifier: GPL-3.0-or-later
//
// Groups, VCA masters and folders as model operations (ADR-0041, ADR-0048).
// The model's Set* operation makes the object when its id is new and
// replaces it when it exists, so create and set differ only in where the id
// comes from and in what is kept.
#include <algorithm>

#include "plan_args.h"
#include "track_plan.h"

namespace sonora::agent::ssp {

using namespace plan_args;

namespace {

template <typename T>
const T* find_object(const std::vector<T>& list, model::Id id) {
    for (const T& x : list)
        if (x.id == id) return &x;
    return nullptr;
}

// The object an id argument names, or a refusal naming the tool to use.
template <typename T>
const T* existing(const std::vector<T>& list, const PlanInput& in, const char* key,
                  const char* prefix, const char* what, model::Id& id, TrackPlan& refusal) {
    const T* found = nullptr;
    if (parse_object_id(text(in.args, key), prefix, id)) found = find_object(list, id);
    if (!found)
        refusal = refuse(text(in.args, key) + " is not a " + what + " of this session; create it first");
    return found;
}

std::uint8_t attribute_bits(const json::Value& args, std::uint8_t otherwise) {
    const json::Value* v = args.find("attributes");
    if (!v || !v->is_array()) return otherwise;
    std::uint8_t bits = 0;
    for (const json::Value& a : v->items()) {
        const std::string& n = a.text();
        if (n == "volume") bits |= model::kGroupVolume;
        if (n == "mute") bits |= model::kGroupMute;
        if (n == "solo") bits |= model::kGroupSolo;
        if (n == "arm") bits |= model::kGroupArm;
        if (n == "selection") bits |= model::kGroupSelection;
        if (n == "edit") bits |= model::kGroupEdit;
    }
    return bits;
}

TrackPlan one(model::Operation op) {
    TrackPlan p;
    p.ops.push_back(std::move(op));
    return p;
}

// A member list that names a track twice is the model's refusal, but the
// message there says "listed twice" without the id; name it here.
bool distinct(const std::vector<model::Id>& members, std::string& why) {
    std::vector<model::Id> sorted = members;
    std::sort(sorted.begin(), sorted.end());
    const auto dup = std::adjacent_find(sorted.begin(), sorted.end());
    if (dup == sorted.end()) return true;
    why = object_id("trk", *dup) + " is listed twice";
    return false;
}

}  // namespace

TrackPlan plan_group_create(const PlanInput& in) {
    model::SetGroup op;
    op.group = in.next_id;
    op.name = text(in.args, "name");
    std::string why;
    if (!tracks(in, "members", op.members, why) || !distinct(op.members, why)) return refuse(why);
    op.attrs = attribute_bits(in.args, model::kGroupVolume | model::kGroupMute |
                                           model::kGroupSolo | model::kGroupArm);
    op.relative = flag(in.args, "relative", true);
    return one(std::move(op));
}

TrackPlan plan_group_set(const PlanInput& in) {
    if (!has(in.args, "group")) return plan_group_create(in);
    model::Id id = 0;
    TrackPlan bad;
    const model::Group* g = existing(in.session.edit->groups, in, "group", "grp", "group", id, bad);
    if (!g) return bad;
    model::SetGroup op;
    op.group = id;
    op.name = has(in.args, "name") ? text(in.args, "name") : g->name;
    op.members = g->members;
    std::string why;
    if (has(in.args, "members")) {
        op.members.clear();
        if (!tracks(in, "members", op.members, why) || !distinct(op.members, why)) return refuse(why);
    }
    op.attrs = attribute_bits(in.args, g->attrs);
    op.relative = flag(in.args, "relative", g->relative);
    op.active = flag(in.args, "active", g->active);
    return one(std::move(op));
}

TrackPlan plan_vca_create(const PlanInput& in) {
    model::SetVca op;
    op.vca = in.next_id;
    op.name = text(in.args, "name");
    std::string why;
    if (!tracks(in, "members", op.members, why) || !distinct(op.members, why)) return refuse(why);
    TrackPlan plan = one(std::move(op));
    if (has(in.args, "gain_db")) {
        model::SetVcaMix mix;
        mix.mix.vca = in.next_id;
        double db = 0;
        in.args.find("gain_db")->to_double(db);
        mix.mix.gain_db = static_cast<float>(db);
        plan.ops.emplace_back(std::move(mix));
    }
    return plan;
}

TrackPlan plan_vca_set(const PlanInput& in) {
    if (!has(in.args, "vca")) {
        if (!has(in.args, "name")) return refuse("a new VCA needs a name; give vca to change one");
        return plan_vca_create(in);
    }
    model::Id id = 0;
    TrackPlan bad;
    const model::Vca* v = existing(in.session.edit->vcas, in, "vca", "vca", "VCA master", id, bad);
    if (!v) return bad;
    TrackPlan plan;
    if (has(in.args, "name") || has(in.args, "members")) {
        model::SetVca op;
        op.vca = id;
        op.name = has(in.args, "name") ? text(in.args, "name") : v->name;
        op.members = v->members;
        std::string why;
        if (has(in.args, "members")) {
            op.members.clear();
            if (!tracks(in, "members", op.members, why) || !distinct(op.members, why))
                return refuse(why);
        }
        plan.ops.emplace_back(std::move(op));
    }
    if (has(in.args, "gain_db")) {
        model::SetVcaMix mix;
        if (const model::VcaMix* was = in.session.mix.find_vca(id)) mix.mix = *was;
        mix.mix.vca = id;
        double db = 0;
        in.args.find("gain_db")->to_double(db);
        mix.mix.gain_db = static_cast<float>(db);
        plan.ops.emplace_back(std::move(mix));
    }
    if (plan.ops.empty()) return refuse("name, members or gain_db: nothing to change");
    return plan;
}

TrackPlan plan_folder_create(const PlanInput& in) {
    model::SetFolder op;
    op.folder = in.next_id;
    op.name = text(in.args, "name");
    std::string why;
    if (!tracks(in, "members", op.members, why) || !distinct(op.members, why)) return refuse(why);
    // A track is in one folder only; the tool that moves tracks between
    // folders is folder.move, so creating over a taken track is refused
    // here with the folder's name instead of the model's bare message.
    for (const model::Folder& f : in.session.edit->folders)
        for (model::Id m : op.members)
            if (std::find(f.members.begin(), f.members.end(), m) != f.members.end())
                return refuse(object_id("trk", m) + " is already in folder " + f.name +
                              "; use folder.move");
    return one(std::move(op));
}

TrackPlan plan_folder_set(const PlanInput& in) {
    if (!has(in.args, "folder")) return plan_folder_create(in);
    model::Id id = 0;
    TrackPlan bad;
    const model::Folder* f = existing(in.session.edit->folders, in, "folder", "fld", "folder", id, bad);
    if (!f) return bad;
    model::SetFolder op;
    op.folder = id;
    op.name = has(in.args, "name") ? text(in.args, "name") : f->name;
    op.members = f->members;
    std::string why;
    if (has(in.args, "members")) {
        op.members.clear();
        if (!tracks(in, "members", op.members, why) || !distinct(op.members, why)) return refuse(why);
    }
    return one(std::move(op));
}

TrackPlan plan_folder_move(const PlanInput& in) {
    std::vector<model::Id> moving;
    std::string why;
    if (!tracks(in, "tracks", moving, why) || !distinct(moving, why)) return refuse(why);
    const std::string target = text(in.args, "folder");
    model::Id to = 0;
    if (target != "none" && !(parse_object_id(target, "fld", to) &&
                              find_object(in.session.edit->folders, to)))
        return refuse(target + " is not a folder of this session; use none to take tracks out");

    const auto in_list = [](const std::vector<model::Id>& l, model::Id id) {
        return std::find(l.begin(), l.end(), id) != l.end();
    };
    TrackPlan plan;
    // Leaving first: a track may be in one folder only, so the old folder
    // lets go before the new one takes it.
    for (const model::Folder& f : in.session.edit->folders) {
        model::SetFolder op{f.id, f.name, {}};
        bool changed = false;
        for (model::Id m : f.members) {
            const bool leaves = in_list(moving, m) && f.id != to;
            changed = changed || leaves;
            if (!leaves) op.members.push_back(m);
        }
        if (changed) plan.ops.emplace_back(std::move(op));
    }
    if (to != 0) {
        const model::Folder* f = find_object(in.session.edit->folders, to);
        model::SetFolder op{f->id, f->name, f->members};
        bool changed = false;
        for (model::Id m : moving)
            if (!in_list(op.members, m)) {
                op.members.push_back(m);
                changed = true;
            }
        if (changed) plan.ops.emplace_back(std::move(op));
    }
    if (plan.ops.empty()) return refuse("those tracks are already where you asked");
    return plan;
}

}  // namespace sonora::agent::ssp
