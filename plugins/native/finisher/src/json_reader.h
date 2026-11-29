// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strict reader the Finisher's data files share (profiles, tip rules):
// every key is required and typed, an unknown key is refused, and the first
// error names the key, so a stale or hand-edited file fails loudly instead
// of changing a correction or a suggestion silently (ADR-0172's rule).
// Control threads only.
#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/json/json.h"

namespace sonora::finisher::detail {

struct Reader {
    explicit Reader(std::string what_) : what(std::move(what_)) {}

    std::string what;
    std::string error;

    bool fail(const std::string& why) {
        if (error.empty()) error = what + ": " + why;
        return false;
    }
    bool parse(std::string_view text, json::Value& root) {
        json::Error e;
        if (!json::parse(text, root, e))
            return fail(e.message + " (line " + std::to_string(e.line) + ")");
        if (!root.is_object()) return fail("the document is not an object");
        return true;
    }
    const json::Value* member(const json::Value& o, const char* key) {
        const json::Value* v = o.is_object() ? o.find(key) : nullptr;
        if (v == nullptr) fail(std::string("missing \"") + key + "\"");
        return v;
    }
    bool only(const json::Value& o, std::initializer_list<const char*> keys, const char* where) {
        for (const auto& m : o.members()) {
            bool known = false;
            for (const char* k : keys) known = known || m.first == k;
            if (!known) return fail(std::string("unknown key \"") + m.first + "\" in " + where);
        }
        return true;
    }
    bool number(const json::Value& o, const char* key, double& out) {
        const json::Value* v = member(o, key);
        if (v == nullptr) return false;
        if (!v->is_number() || !v->to_double(out)) return fail(std::string("\"") + key + "\" is not a number");
        return true;
    }
    bool text(const json::Value& o, const char* key, std::string& out) {
        const json::Value* v = member(o, key);
        if (v == nullptr) return false;
        if (!v->is_string()) return fail(std::string("\"") + key + "\" is not a string");
        out = v->text();
        return true;
    }
    const json::Value* object(const json::Value& o, const char* key) {
        const json::Value* v = member(o, key);
        if (v != nullptr && !v->is_object()) {
            fail(std::string("\"") + key + "\" is not an object");
            return nullptr;
        }
        return v;
    }
    const json::Value* array(const json::Value& o, const char* key) {
        const json::Value* v = member(o, key);
        if (v != nullptr && !v->is_array()) {
            fail(std::string("\"") + key + "\" is not an array");
            return nullptr;
        }
        return v;
    }
    bool numbers(const json::Value& o, const char* key, std::vector<double>& out) {
        const json::Value* a = array(o, key);
        if (a == nullptr) return false;
        out.clear();
        for (const json::Value& v : a->items()) {
            double d = 0.0;
            if (!v.is_number() || !v.to_double(d)) return fail(std::string("\"") + key + "\" holds a non-number");
            out.push_back(d);
        }
        return true;
    }
    bool strings(const json::Value& o, const char* key, std::vector<std::string>& out) {
        const json::Value* a = array(o, key);
        if (a == nullptr) return false;
        out.clear();
        for (const json::Value& v : a->items()) {
            if (!v.is_string()) return fail(std::string("\"") + key + "\" holds a non-string");
            out.push_back(v.text());
        }
        return true;
    }
};

}  // namespace sonora::finisher::detail
