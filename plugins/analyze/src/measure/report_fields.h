// SPDX-License-Identifier: GPL-3.0-or-later
//
// Field readers shared by the report's parser: each names the field it
// refuses, prefixed with where it sits ("bands[3].").
#pragma once

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>

#include "sonora/json/json.h"

namespace sonora::analyze::measure::detail {

using json::Value;

inline bool fail(std::string& error, const std::string& what) {
    error = what;
    return false;
}

inline const Value* member(const Value& obj, const char* key, Value::Type type,
                           const std::string& where, std::string& error) {
    const Value* v = obj.find(key);
    if (!v) {
        error = where + key + ": missing";
        return nullptr;
    }
    if (v->type() != type) {
        error = where + key + ": wrong type";
        return nullptr;
    }
    return v;
}

inline bool number(const Value& obj, const char* key, const std::string& where,
                   double lo, double hi, double& out, std::string& error) {
    const Value* v = member(obj, key, Value::Type::Number, where, error);
    if (!v) return false;
    if (!v->to_double(out) || !std::isfinite(out))
        return fail(error, where + key + ": not a finite number");
    if (out < lo || out > hi) return fail(error, where + key + ": out of range");
    return true;
}

inline bool integer(const Value& obj, const char* key, const std::string& where,
                    std::int64_t lo, std::int64_t hi, std::int64_t& out, std::string& error) {
    const Value* v = member(obj, key, Value::Type::Number, where, error);
    if (!v) return false;
    if (!v->to_int64(out)) return fail(error, where + key + ": not an integer");
    if (out < lo || out > hi) return fail(error, where + key + ": out of range");
    return true;
}

inline bool text(const Value& obj, const char* key, const std::string& where,
                 std::string& out, std::string& error) {
    const Value* v = member(obj, key, Value::Type::String, where, error);
    if (!v) return false;
    out = v->text();
    if (out.empty()) return fail(error, where + key + ": empty");
    return true;
}

// Objects are closed (schema policy): a key outside `allowed` is refused.
inline bool closed(const Value& obj, std::initializer_list<const char*> allowed,
                   const std::string& where, std::string& error) {
    for (const auto& m : obj.members()) {
        bool known = false;
        for (const char* k : allowed) known = known || m.first == k;
        if (!known) return fail(error, where + m.first + ": unknown key");
    }
    return true;
}

}  // namespace sonora::analyze::measure::detail
