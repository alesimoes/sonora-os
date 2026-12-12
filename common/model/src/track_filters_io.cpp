// SPDX-License-Identifier: GPL-3.0-or-later
#include "track_filters_io.h"

#include <initializer_list>

namespace sonora::model::detail {

namespace {

json::Value filter_value(const TrackFilter& f) {
    json::Value v = json::Value::object();
    v.set("on", json::Value::boolean(f.enabled));
    v.set("hz", json::Value::number_float(f.freq_hz));
    v.set("slope", json::Value::integer(f.slope_db));
    return v;
}

bool only_keys(const json::Value& v, std::initializer_list<const char*> keys, std::string& bad) {
    for (const auto& m : v.members()) {
        bool known = false;
        for (const char* k : keys) known = known || m.first == k;
        if (!known) {
            bad = m.first;
            return false;
        }
    }
    return true;
}

std::string read_filter(const json::Value& v, const char* name, TrackFilter& f,
                        std::string& where) {
    where = name;
    if (!v.is_object()) return "must be an object";
    std::string bad;
    if (!only_keys(v, {"on", "hz", "slope"}, bad)) {
        where += "." + bad;
        return "is not a key of a strip filter";
    }
    const json::Value* on = v.find("on");
    const json::Value* hz = v.find("hz");
    const json::Value* slope = v.find("slope");
    if (on == nullptr || hz == nullptr || slope == nullptr) {
        return "needs \"on\", \"hz\" and \"slope\"";
    }
    if (!on->is_bool()) {
        where += ".on";
        return "must be true or false";
    }
    f.enabled = on->as_bool();
    if (!hz->is_number() || !hz->to_float(f.freq_hz)) {
        where += ".hz";
        return "must be a number";
    }
    std::int64_t s = 0;
    if (!slope->is_integer_lexeme() || !slope->to_int64(s) || s < 0 || s > 255) {
        where += ".slope";
        return "must be 12 or 24";
    }
    f.slope_db = static_cast<std::uint8_t>(s);
    where.clear();
    return {};
}

}  // namespace

json::Value track_filters_value(const TrackFilters& f) {
    json::Value v = json::Value::object();
    v.set("hp", filter_value(f.hp));
    v.set("lp", filter_value(f.lp));
    return v;
}

std::string read_track_filters(const json::Value& v, TrackFilters& out, std::string& where) {
    where.clear();
    if (!v.is_object()) return "must be an object";
    std::string bad;
    if (!only_keys(v, {"hp", "lp"}, bad)) {
        where = bad;
        return "is not a strip filter";
    }
    const json::Value* hp = v.find("hp");
    const json::Value* lp = v.find("lp");
    if (hp == nullptr || lp == nullptr) return "needs \"hp\" and \"lp\"";
    TrackFilters f;
    std::string why = read_filter(*hp, "hp", f.hp, where);
    if (why.empty()) why = read_filter(*lp, "lp", f.lp, where);
    if (!why.empty()) return why;
    std::string at;
    why = track_filters_problem(f, at);
    if (!why.empty()) {
        // track_filters_problem names the struct's fields; the file's keys
        // are "hz" and "slope".
        where = at.substr(0, 2) + (at.find("freq") != std::string::npos ? ".hz" : ".slope");
        return why;
    }
    out = f;
    return {};
}

}  // namespace sonora::model::detail
