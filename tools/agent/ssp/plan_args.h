// SPDX-License-Identifier: GPL-3.0-or-later
//
// Argument readers shared by the T3d plans. The arguments already passed
// the tool's schema, so these only convert; a refusal is returned for what
// the schema cannot say (an id that names nothing).
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <sonora/json/json.h>
#include "track_plan.h"

namespace sonora::agent::ssp::plan_args {

inline TrackPlan refuse(std::string why) {
    TrackPlan p;
    p.refusal = std::move(why);
    return p;
}

inline bool has(const json::Value& args, const char* key) { return args.find(key) != nullptr; }

inline std::string text(const json::Value& args, const char* key) {
    const json::Value* v = args.find(key);
    return v && v->is_string() ? v->text() : std::string();
}

inline std::int64_t integer(const json::Value& args, const char* key, std::int64_t otherwise) {
    const json::Value* v = args.find(key);
    std::int64_t n = 0;
    return v && v->to_int64(n) ? n : otherwise;
}

inline bool flag(const json::Value& args, const char* key, bool otherwise) {
    const json::Value* v = args.find(key);
    return v && v->is_bool() ? v->as_bool() : otherwise;
}

// Track ids of an array argument; false with `why` for one that is not a
// "trk:N" or names no track of the session.
inline bool tracks(const PlanInput& in, const char* key, std::vector<model::Id>& out,
                   std::string& why) {
    const json::Value* v = in.args.find(key);
    if (!v || !v->is_array()) return true;
    for (const json::Value& item : v->items()) {
        model::Id id = 0;
        if (!item.is_string() || !parse_object_id(item.text(), "trk", id)) {
            why = "members are track ids like trk:12";
            return false;
        }
        bool exists = false;
        for (const auto& t : in.session.edit->tracks) exists = exists || t->id == id;
        if (!exists) {
            why = item.text() + " is not a track of this session";
            return false;
        }
        out.push_back(id);
    }
    return true;
}

}  // namespace sonora::agent::ssp::plan_args
