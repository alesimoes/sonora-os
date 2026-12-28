// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_auto.h"

#include <cmath>
#include <cstdlib>
#include <utility>

#include "refusal.h"

namespace sonora::agent::ssp {
namespace {

using json::Value;

const char* const kTools[] = {"automation.edit", "marker.move", "marker.remove"};

// The numeric id after the last ':' or '/' of "trk:12", "bus:3", "snd:4",
// "ins:12/2", "mrk:5", when the prefix is one of `prefixes` (comma
// separated). Ids are the engine's opaque form; only the number is read.
bool id_of(const std::string& text, const char* prefixes, std::int64_t& out) {
    const std::size_t colon = text.find(':');
    if (colon == std::string::npos) return false;
    const std::string prefix = text.substr(0, colon);
    bool known = false;
    std::string list = std::string(prefixes) + ",";
    for (std::size_t at = 0; at < list.size();) {
        const std::size_t end = list.find(',', at);
        if (list.substr(at, end - at) == prefix) known = true;
        at = end + 1;
    }
    const std::size_t last = text.find_last_of(":/");
    const std::string digits = text.substr(last + 1);
    if (!known || digits.empty() || digits.size() > 15 ||
        digits.find_first_not_of("0123456789") != std::string::npos) {
        return false;
    }
    out = std::strtoll(digits.c_str(), nullptr, 10);
    return out > 0;
}

std::string text_of(const Value& args, const char* key) {
    const Value* v = args.find(key);
    return v != nullptr && v->is_string() ? v->text() : std::string();
}

bool int_of(const Value& args, const char* key, std::int64_t& out) {
    const Value* v = args.find(key);
    return v != nullptr && v->is_number() && v->to_int64(out);
}

bool member_text(const Value& member, std::string& out, std::string& why) {
    return json::write(member, out, why);
}

Value pair(std::int64_t a, std::int64_t b) {
    Value v = Value::array();
    v.push(Value::integer(a));
    v.push(Value::integer(b));
    return v;
}

// "master" is the Master (the model's kMasterOutput, 0).
bool strip_of(const std::string& text, std::int64_t& out, std::string& why) {
    if (text == "master") {
        out = 0;
        return true;
    }
    if (id_of(text, "trk,bus", out)) return true;
    why = "strip must be a trk:N or bus:N id the engine issued, or \"master\"";
    return false;
}

bool points_of(const Value& args, std::int64_t from, std::int64_t to, Value& out,
               std::string& why) {
    const Value* list = args.find("points");
    out = Value::array();
    std::int64_t previous = -1;
    int at_previous = 0;
    for (const Value& p : list->items()) {
        std::int64_t at = 0;
        float value = 0.0f;
        const Value* v = p.find("value");
        if (!int_of(p, "at", at) || v == nullptr || !v->to_float(value) || !std::isfinite(value)) {
            why = "points must be {at, value} with a finite value";
            return false;
        }
        if (at < from || at >= to || at < previous) {
            why = "points must lie inside [from, to) and be sorted by frame";
            return false;
        }
        at_previous = at == previous ? at_previous + 1 : 1;
        if (at_previous > 2) {
            why = "at most two points at one frame";
            return false;
        }
        previous = at;
        Value row = Value::array();
        row.push(Value::integer(at));
        row.push(Value::number_float(value));
        out.push(std::move(row));
    }
    return true;
}

bool automation_edit(const Value& args, std::string& member, std::string& why) {
    std::int64_t strip = 0, from = 0, to = 0, insert = 0, send = 0;
    if (!strip_of(text_of(args, "strip"), strip, why)) return false;
    if (!int_of(args, "from", from) || !int_of(args, "to", to) || to <= from) {
        why = "from and to are frames with to after from";
        return false;
    }
    const std::string param = text_of(args, "param");
    const bool plugin = param == "plugin";
    const bool sends = param == "send_level" || param == "send_pan";
    const bool has_insert = args.find("insert") != nullptr, has_key = args.find("key") != nullptr,
               has_send = args.find("send") != nullptr;
    if (plugin != (has_insert && has_key) || (!plugin && (has_insert || has_key))) {
        why = "a plugin lane names an insert and a key, and no other lane does";
        return false;
    }
    if (sends != has_send) {
        why = "a send lane names its send, and no other lane does";
        return false;
    }
    if (plugin && !id_of(text_of(args, "insert"), "ins", insert)) {
        why = "insert must be an ins:T/N id the engine issued";
        return false;
    }
    if (sends && !id_of(text_of(args, "send"), "snd", send)) {
        why = "send must be a snd:N id the engine issued";
        return false;
    }
    Value points;
    if (!points_of(args, from, to, points, why)) return false;
    // Members in the order op_codec writes them, so the bytes are canonical.
    Value m = Value::object();
    m.set("op", Value::string("EditAutomation"));
    m.set("track", Value::integer(strip));
    m.set("param", Value::string(param));
    if (plugin) {
        m.set("insert", Value::integer(insert));
        m.set("key", Value::string(text_of(args, "key")));
    }
    if (sends) m.set("send", Value::integer(send));
    m.set("range", pair(from, to));
    m.set("points", std::move(points));
    return member_text(m, member, why);
}

bool marker_member(const std::string& tool, const Value& args, std::string& member,
                   std::string& why) {
    std::int64_t id = 0;
    if (!id_of(text_of(args, "marker"), "mrk,mk", id)) {
        // "mk" is what timeline.read called them before it gave this form.
        why = "marker must be a mrk:N id the engine issued";
        return false;
    }
    Value m = Value::object();
    // A length asks for both ends at once (ADR-0418).
    const bool ranged = tool == "marker.move" && args.find("length") != nullptr;
    m.set("op", Value::string(ranged                  ? "SetMarkerRange"
                              : tool == "marker.move" ? "MoveMarker"
                                                      : "RemoveMarker"));
    m.set("marker", Value::integer(id));
    if (tool == "marker.move") {
        std::int64_t position = 0;
        if (!int_of(args, "position", position) || position < 0) {
            why = "position is a frame";
            return false;
        }
        m.set("position", Value::integer(position));
        if (ranged) {
            std::int64_t length = 0;
            if (!int_of(args, "length", length) || length < 0) {
                why = "length is a number of frames";
                return false;
            }
            m.set("length", Value::integer(length));
        }
    }
    return member_text(m, member, why);
}

}  // namespace

bool build_auto_member(const std::string& tool, const Value& args, std::string& member,
                       std::string& why) {
    if (tool == "automation.edit") return automation_edit(args, member, why);
    if (tool == "marker.move" || tool == "marker.remove") {
        return marker_member(tool, args, member, why);
    }
    why = tool + " is not an automation or marker tool";
    return false;
}

std::vector<ToolSpec> WriteAutoProvider::tools() const {
    std::vector<ToolSpec> out;
    for (const char* name : kTools) {
        if (const ToolSpec* s = catalog_.find(name)) out.push_back(*s);
    }
    return out;
}

ToolResult WriteAutoProvider::call(const std::string& tool, const Value& args,
                                   const CallContext&) {
    std::string member, why;
    if (!build_auto_member(tool, args, member, why)) {
        ToolResult r;
        r.is_error = true;
        r.word = kWordInvalidArguments;
        r.message = std::string(kWordInvalidArguments) + ": " + why;
        return r;
    }
    return session_.apply(tool, text_of(args, "reason"), {std::move(member)});
}

}  // namespace sonora::agent::ssp
