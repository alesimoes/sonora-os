// SPDX-License-Identifier: GPL-3.0-or-later
#include "input_stage_io.h"

#include "session_migrations.h"

namespace sonora::model::detail {

json::Value input_stage_value(const InputStage& s) {
    json::Value v = json::Value::object();
    v.set("trim_db", json::Value::number_float(s.trim_db));
    v.set("invert", json::Value::boolean(s.invert));
    return v;
}

std::string read_input_stage(const json::Value& v, InputStage& out, std::string& where) {
    where.clear();
    if (!v.is_object()) return "must be an object";
    for (const auto& m : v.members()) {
        if (m.first != "trim_db" && m.first != "invert") {
            where = m.first;
            return "is not a key of the input stage";
        }
    }
    const json::Value* trim = v.find("trim_db");
    const json::Value* invert = v.find("invert");
    if (trim == nullptr || invert == nullptr) return "needs \"trim_db\" and \"invert\"";
    InputStage s;
    if (!trim->is_number() || !trim->to_float(s.trim_db)) {
        where = "trim_db";
        return "must be a number";
    }
    if (!invert->is_bool()) {
        where = "invert";
        return "must be true or false";
    }
    s.invert = invert->as_bool();
    const std::string why = input_stage_problem(s);
    if (!why.empty()) {
        where = "trim_db";
        return why;
    }
    if (s.is_default()) return "is written only when not the default";
    out = s;
    return {};
}

// Nothing is filled in: "input_stage" is written only when it is not the
// default, and the default is what every older session played. A file at 38
// or lower that holds it is refused, as a reader of that version would.
bool v38_to_v39(json::Value& root, std::vector<Repair>&, std::string& error) {
    const json::Value* tracks = root.find("tracks");
    for (std::size_t i = 0; tracks != nullptr && tracks->is_array() && i < tracks->items().size();
         ++i) {
        const json::Value& t = tracks->items()[i];
        if (t.is_object() && t.find("input_stage") != nullptr) {
            error = "tracks[" + std::to_string(i) +
                    "] has \"input_stage\", which version 38 does not define";
            return false;
        }
    }
    return true;
}

}  // namespace sonora::model::detail
