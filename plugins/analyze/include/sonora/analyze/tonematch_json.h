// SPDX-License-Identifier: GPL-3.0-or-later
//
// Strict-JSON helpers shared by the tonematch contract headers (ADR-0309):
// feature sets, chain proposals and the report all refuse unknown keys,
// missing keys and non-finite numbers the same way, with a message that
// names the document and the key. Offline only; allocates.
#pragma once

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

#include "sonora/json/json.h"

namespace sonora::analyze::tonematch_json {

inline json::Value num(double v) { return json::Value::number_float(static_cast<float>(v)); }

// Every member of `obj` is one of `keys`, and every key in `required` is present.
inline bool keys_ok(const json::Value& obj, std::initializer_list<const char*> keys,
                    std::initializer_list<const char*> required, const char* doc, std::string& error) {
    if (!obj.is_object()) {
        error = std::string(doc) + ": not an object";
        return false;
    }
    for (const auto& m : obj.members()) {
        bool known = false;
        for (const char* k : keys) known = known || m.first == k;
        if (!known) {
            error = std::string(doc) + ": unknown key '" + m.first + "'";
            return false;
        }
    }
    for (const char* k : required) {
        if (!obj.find(k)) {
            error = std::string(doc) + ": '" + k + "' missing";
            return false;
        }
    }
    return true;
}

inline bool read_double(const json::Value& obj, const char* key, double& out, const char* doc,
                        std::string& error) {
    const json::Value* v = obj.find(key);
    if (!v || !v->is_number() || !v->to_double(out) || !std::isfinite(out)) {
        error = std::string(doc) + ": '" + key + "' missing or not a finite number";
        return false;
    }
    return true;
}

inline bool read_int(const json::Value& obj, const char* key, std::int64_t& out, const char* doc,
                     std::string& error) {
    const json::Value* v = obj.find(key);
    if (!v || !v->is_number() || !v->to_int64(out)) {
        error = std::string(doc) + ": '" + key + "' missing or not an integer";
        return false;
    }
    return true;
}

inline bool read_string(const json::Value& obj, const char* key, std::string& out, const char* doc,
                        std::string& error) {
    const json::Value* v = obj.find(key);
    if (!v || !v->is_string()) {
        error = std::string(doc) + ": '" + key + "' missing or not a string";
        return false;
    }
    out = v->text();
    return true;
}

inline bool read_bool(const json::Value& obj, const char* key, bool& out, const char* doc, std::string& error) {
    const json::Value* v = obj.find(key);
    if (!v || !v->is_bool()) {
        error = std::string(doc) + ": '" + key + "' missing or not a boolean";
        return false;
    }
    out = v->as_bool();
    return true;
}

inline bool parse_root(std::string_view text, json::Value& root, const char* doc, std::string& error) {
    json::Error jerr;
    if (!json::parse(text, root, jerr)) {
        error = std::string(doc) + ": " + jerr.message + " at line " + std::to_string(jerr.line);
        return false;
    }
    return true;
}

}  // namespace sonora::analyze::tonematch_json
