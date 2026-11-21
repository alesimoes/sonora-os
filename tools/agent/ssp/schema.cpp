// SPDX-License-Identifier: GPL-3.0-or-later
#include "schema.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace sonora::agent::ssp {
namespace {

using json::Value;

constexpr std::string_view kKnown[] = {
    "type", "properties", "required", "additionalProperties", "enum", "const",
    "minimum", "maximum", "exclusiveMinimum", "exclusiveMaximum", "minLength",
    "maxLength", "items", "minItems", "maxItems",
    // Annotations: no effect on validation.
    "$schema", "$id", "title", "description", "default", "examples"};

bool known(std::string_view key) {
    for (auto k : kKnown)
        if (k == key) return true;
    return false;
}

bool type_matches(std::string_view type, const Value& v) {
    if (type == "null") return v.is_null();
    if (type == "boolean") return v.is_bool();
    if (type == "number") return v.is_number();
    if (type == "integer") return v.is_number() && v.is_integer_lexeme();
    if (type == "string") return v.is_string();
    if (type == "array") return v.is_array();
    if (type == "object") return v.is_object();
    return false;
}

std::size_t code_points(const std::string& s) {
    std::size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

bool number_of(const Value* v, double& out) {
    return v && v->is_number() && v->to_double(out);
}

bool fail(std::string& error, const std::string& path, const std::string& why) {
    error = path + ": " + why;
    return false;
}

bool check_type(const Value& schema, const Value& v, const std::string& path,
                std::string& error) {
    const Value* t = schema.find("type");
    if (!t) return true;
    if (t->is_string()) {
        return type_matches(t->text(), v) ||
               fail(error, path, "must be of type " + t->text());
    }
    for (const auto& alt : t->items())
        if (alt.is_string() && type_matches(alt.text(), v)) return true;
    return fail(error, path, "has a type the schema does not allow");
}

bool check_number(const Value& schema, const Value& v, const std::string& path,
                  std::string& error) {
    if (!v.is_number()) return true;
    double x = 0, lim = 0;
    if (!v.to_double(x)) return fail(error, path, "is not a finite number");
    if (number_of(schema.find("minimum"), lim) && x < lim)
        return fail(error, path, "must be >= " + schema.find("minimum")->text());
    if (number_of(schema.find("maximum"), lim) && x > lim)
        return fail(error, path, "must be <= " + schema.find("maximum")->text());
    if (number_of(schema.find("exclusiveMinimum"), lim) && x <= lim)
        return fail(error, path, "must be > " + schema.find("exclusiveMinimum")->text());
    if (number_of(schema.find("exclusiveMaximum"), lim) && x >= lim)
        return fail(error, path, "must be < " + schema.find("exclusiveMaximum")->text());
    return true;
}

bool check_string(const Value& schema, const Value& v, const std::string& path,
                  std::string& error) {
    if (!v.is_string()) return true;
    std::int64_t lim = 0;
    const std::size_t n = code_points(v.text());
    const Value* mn = schema.find("minLength");
    const Value* mx = schema.find("maxLength");
    if (mn && mn->to_int64(lim) && n < static_cast<std::size_t>(lim))
        return fail(error, path, "is shorter than " + mn->text());
    if (mx && mx->to_int64(lim) && n > static_cast<std::size_t>(lim))
        return fail(error, path, "is longer than " + mx->text());
    return true;
}

bool check_value(const Value& schema, const Value& v, const std::string& path,
                 std::string& error);

bool check_array(const Value& schema, const Value& v, const std::string& path,
                 std::string& error) {
    if (!v.is_array()) return true;
    std::int64_t lim = 0;
    const auto n = static_cast<std::int64_t>(v.items().size());
    const Value* mn = schema.find("minItems");
    const Value* mx = schema.find("maxItems");
    if (mn && mn->to_int64(lim) && n < lim)
        return fail(error, path, "has fewer than " + mn->text() + " items");
    if (mx && mx->to_int64(lim) && n > lim)
        return fail(error, path, "has more than " + mx->text() + " items");
    if (const Value* items = schema.find("items")) {
        for (std::size_t i = 0; i < v.items().size(); ++i)
            if (!check_value(*items, v.items()[i],
                             path + "[" + std::to_string(i) + "]", error))
                return false;
    }
    return true;
}

bool check_object(const Value& schema, const Value& v, const std::string& path,
                  std::string& error) {
    if (!v.is_object()) return true;
    if (const Value* req = schema.find("required")) {
        for (const auto& name : req->items())
            if (!v.find(name.text()))
                return fail(error, path, "is missing \"" + name.text() + "\"");
    }
    const Value* props = schema.find("properties");
    const Value* extra = schema.find("additionalProperties");
    const bool closed = extra && extra->is_bool() && !extra->as_bool();
    for (const auto& [key, member] : v.members()) {
        const Value* sub = props ? props->find(key) : nullptr;
        if (!sub) {
            // The key is the model's text: echo it only as JSON data, so a
            // newline or quote in it cannot shape the message.
            if (closed) return fail(error, path, "has an unknown property");
            continue;
        }
        if (!check_value(*sub, member, path + "." + key, error)) return false;
    }
    return true;
}

bool check_value(const Value& schema, const Value& v, const std::string& path,
                 std::string& error) {
    if (schema.is_bool()) {
        return schema.as_bool() || fail(error, path, "is not allowed");
    }
    if (!check_type(schema, v, path, error)) return false;
    if (const Value* c = schema.find("const"); c && *c != v)
        return fail(error, path, "must be the constant value");
    if (const Value* e = schema.find("enum")) {
        bool hit = false;
        for (const auto& alt : e->items()) hit = hit || alt == v;
        if (!hit) return fail(error, path, "is not one of the allowed values");
    }
    return check_number(schema, v, path, error) &&
           check_string(schema, v, path, error) &&
           check_array(schema, v, path, error) &&
           check_object(schema, v, path, error);
}

bool check_schema_at(const Value& schema, const std::string& path,
                     std::string& error) {
    if (schema.is_bool()) return true;
    if (!schema.is_object()) return fail(error, path, "schema must be an object");
    for (const auto& [key, sub] : schema.members()) {
        if (!known(key)) return fail(error, path, "unsupported keyword " + key);
        if (key == "additionalProperties" && !(sub.is_bool() && !sub.as_bool()))
            return fail(error, path, "additionalProperties must be false");
    }
    if (const Value* props = schema.find("properties")) {
        for (const auto& [key, sub] : props->members())
            if (!check_schema_at(sub, path + "." + key, error)) return false;
    }
    if (const Value* items = schema.find("items"))
        return check_schema_at(*items, path + "[]", error);
    return true;
}

}  // namespace

bool check_schema(const json::Value& schema, std::string& error) {
    return check_schema_at(schema, "$", error);
}

bool validate(const json::Value& schema, const json::Value& value,
              std::string& error) {
    return check_value(schema, value, "$", error);
}

}  // namespace sonora::agent::ssp
