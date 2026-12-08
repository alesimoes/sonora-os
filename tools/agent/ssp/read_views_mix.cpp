// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mixer and the automation lanes: faders, pans, sends, buses, inserts
// with plug-in identity and parameter values.
#include <string>
#include <vector>

#include "read_common.h"
#include "read_strips.h"
#include "read_views.h"

namespace sonora::agent::ssp::read {
namespace {

constexpr std::size_t kMixerParams = 8;      // per insert in the mixer; insert.get has all
constexpr std::size_t kInsertParams = 512;
constexpr std::size_t kDefaultPoints = 32;
constexpr std::size_t kMaxPoints = 512;

std::string text_arg(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

json::Value send_line(const json::Value& s) {
    json::Value out = json::Value::object();
    // send.set and send.remove name the send by this id.
    out.set("id", text(opaque("snd:", s.find("id"))));
    copy_keys(s, out, {"slot"});
    out.set("bus", text(opaque("bus:", s.find("bus"))));
    copy_keys(s, out, {"level_db", "pan", "follow_pan", "mute", "pre"});
    return out;
}

json::Value mixer_line(const Strip& s) {
    const json::Value& v = *s.value;
    json::Value out = json::Value::object();
    out.set("id", text(s.id));
    out.set("role", text(s.kind));
    copy_keys(v, out, {"name", "gain_db", "pan", "pan_law_db", "mute", "solo", "solo_safe",
                       "automation_mode"});
    if (const json::Value* m = array_of(v, "members"))   // a VCA's: groups.list names them
        out.set("member_count", integer(static_cast<std::int64_t>(m->items().size())));
    if (const json::Value* o = v.find("output"); o && o->is_number())
        out.set("output", text(number_of(o) > 0 ? opaque("bus:", o) : "master"));
    if (const json::Value* sends = array_of(v, "sends")) {
        json::Value list = json::Value::array();
        for (const json::Value& x : sends->items()) list.push(send_line(x));
        out.set("sends", std::move(list));
    }
    if (const json::Value* ins = array_of(v, "inserts")) {
        json::Value list = json::Value::array();
        for (const json::Value& x : ins->items()) list.push(insert_view(s, x, kMixerParams));
        out.set("inserts", std::move(list));
    }
    return out;
}

const json::Value* find_insert(const Strip& s, std::int64_t slot) {
    const json::Value* ins = array_of(*s.value, "inserts");
    if (!ins) return nullptr;
    for (const json::Value& x : ins->items())
        if (number_of(x.find("slot"), -1) == slot) return &x;
    return nullptr;
}

// "ins:12/2" or "ins:master/0": the strip's owner key and the slot.
bool parse_insert_ref(const std::string& ref, std::string& owner, std::int64_t& slot) {
    const std::size_t slash = ref.find('/');
    if (ref.compare(0, 4, "ins:") != 0 || slash == std::string::npos || slash <= 4) return false;
    owner = ref.substr(4, slash - 4);
    return parse_opaque("s:" + ref.substr(slash + 1), "s:", slot);
}

const Strip* strip_by_owner(const std::vector<Strip>& strips, const std::string& owner) {
    for (const Strip& s : strips)
        if (s.owner == owner && s.kind != "vca") return &s;
    return nullptr;
}

// The lane's insert and send named the way the other views name them.
json::Value lane_line(const Strip& s, const json::Value& lane, std::size_t max_points) {
    json::Value out = json::Value::object();
    copy_keys(lane, out, {"param", "key"});
    if (const json::Value* iid = lane.find("insert")) {
        if (const json::Value* ins = array_of(*s.value, "inserts"))
            for (const json::Value& x : ins->items())
                if (x.find("id") && *x.find("id") == *iid)
                    out.set("insert", text("ins:" + s.owner + "/" + std::to_string(number_of(x.find("slot")))));
    }
    if (const json::Value* sid = lane.find("send")) {
        if (const json::Value* sends = array_of(*s.value, "sends"))
            for (const json::Value& x : sends->items())
                if (x.find("id") && *x.find("id") == *sid) copy_keys(x, out, {"slot"});
    }
    const json::Value* points = array_of(lane, "points");
    const std::size_t total = points ? points->items().size() : 0;
    out.set("point_count", integer(static_cast<std::int64_t>(total)));
    json::Value list = json::Value::array();
    for (std::size_t i = 0; points && i < total && i < max_points; ++i) list.push(points->items()[i]);
    out.set("points", std::move(list));
    out.set("points_truncated", json::Value::boolean(total > max_points));
    return out;
}

}  // namespace

ToolResult mixer_read(const json::Value& doc, const json::Value& args) {
    const std::vector<Strip> strips = strips_of(doc);
    std::vector<const json::Value*> refs;
    for (const Strip& s : strips) refs.push_back(s.value);
    return ok(paged(refs, page_of(args, 25, 100), [&](const json::Value& v) {
        for (const Strip& s : strips)
            if (s.value == &v) return mixer_line(s);
        return json::Value::null();
    }));
}

ToolResult insert_get(const json::Value& doc, const json::Value& args) {
    const std::string ref = text_arg(args, "insert");
    std::string owner;
    std::int64_t slot = 0;
    if (!parse_insert_ref(ref, owner, slot)) return bad_argument("insert ids look like ins:12/2");
    const std::vector<Strip> strips = strips_of(doc);
    const Strip* s = strip_by_owner(strips, owner);
    const json::Value* ins = s ? find_insert(*s, slot) : nullptr;
    if (!ins) return bad_argument("no insert " + ref + " in the session");
    json::Value out = insert_view(*s, *ins, kInsertParams);
    out.set("strip", text(s->id));
    return ok(std::move(out));
}

ToolResult automation_read(const json::Value& doc, const json::Value& args) {
    const std::string ref = text_arg(args, "strip");
    const std::vector<Strip> strips = strips_of(doc);
    const Strip* s = find_strip(strips, ref);
    if (!s) return bad_argument("no strip " + ref + " in the session (trk:12, bus:3, master)");
    const Page points = page_of([&] {
        json::Value p = json::Value::object();
        if (const json::Value* v = args.find("points")) p.set("limit", *v);
        return p;
    }(), kDefaultPoints, kMaxPoints);
    json::Value out = json::Value::object();
    out.set("strip", text(s->id));
    copy_keys(*s->value, out, {"automation_mode"});
    out.set("lanes", paged(pointers(array_of(*s->value, "automation")), page_of(args, 20, 100),
                           [&](const json::Value& lane) { return lane_line(*s, lane, points.limit); }));
    return ok(std::move(out));
}

}  // namespace sonora::agent::ssp::read
