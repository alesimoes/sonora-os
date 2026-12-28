// SPDX-License-Identifier: GPL-3.0-or-later
//
// Strict reading of one JSON object: every field present, of its type and in
// range, and no field the schema does not name. The first problem is kept as
// a sentence that names the field.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/json/json.h"

namespace sonora::drumkit {

class Fields {
public:
    Fields(const json::Value& object, std::string where, std::string& error)
        : object_(object), where_(std::move(where)), error_(error) {
        if (!object_.is_object()) fail("is not an object");
    }

    // Null once anything failed.
    const json::Value* get(const char* key) {
        if (!ok_) return nullptr;
        seen_.emplace_back(key);
        const json::Value* v = object_.find(key);
        if (v == nullptr) fail(std::string("has no \"") + key + "\"");
        return v;
    }
    bool text(const char* key, std::string& out, std::size_t max_bytes) {
        const json::Value* v = get(key);
        if (v == nullptr) return false;
        if (!v->is_string() || v->text().size() > max_bytes) return wrong(key);
        out = v->text();
        return true;
    }
    bool boolean(const char* key, bool& out) {
        const json::Value* v = get(key);
        if (v == nullptr) return false;
        if (!v->is_bool()) return wrong(key);
        out = v->as_bool();
        return true;
    }
    template <class Int>
    bool integer(const char* key, Int& out, std::int64_t lo, std::int64_t hi) {
        const json::Value* v = get(key);
        if (v == nullptr) return false;
        std::int64_t n = 0;
        if (!v->is_number() || !v->to_int64(n) || n < lo || n > hi) return wrong(key);
        out = static_cast<Int>(n);
        return true;
    }
    bool number(const char* key, float& out, float lo, float hi) {
        const json::Value* v = get(key);
        if (v == nullptr) return false;
        float f = 0.0f;
        if (!v->is_number() || !v->to_float(f) || !(f >= lo && f <= hi)) return wrong(key);
        out = f;
        return true;
    }
    // One of the words; the word's place is the enum's value.
    template <class Enum, std::size_t N>
    bool word(const char* key, Enum& out, const char* const (&words)[N]) {
        const json::Value* v = get(key);
        if (v == nullptr) return false;
        for (std::size_t i = 0; v->is_string() && i < N; ++i) {
            if (v->text() == words[i]) {
                out = static_cast<Enum>(i);
                return true;
            }
        }
        return wrong(key);
    }
    const std::vector<json::Value>* array(const char* key, std::size_t max_items) {
        const json::Value* v = get(key);
        if (v == nullptr) return nullptr;
        if (!v->is_array() || v->items().size() > max_items) {
            wrong(key);
            return nullptr;
        }
        return &v->items();
    }
    // Last: true when all went well and nothing was left unread.
    bool done() {
        if (!ok_) return false;
        for (const auto& m : object_.members()) {
            if (std::find(seen_.begin(), seen_.end(), m.first) == seen_.end()) {
                return fail("has an unknown field \"" + m.first + "\"");
            }
        }
        return true;
    }

private:
    bool wrong(const char* key) { return fail(std::string("has a \"") + key + "\" that is not valid"); }
    bool fail(const std::string& why) {
        if (ok_) error_ = where_ + " " + why;
        ok_ = false;
        return false;
    }

    const json::Value& object_;
    std::string where_;
    std::string& error_;
    std::vector<std::string> seen_;
    bool ok_ = true;
};

inline constexpr const char* kDrumWords[] = {"kick", "snare"};

}  // namespace sonora::drumkit
