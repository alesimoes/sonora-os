// SPDX-License-Identifier: GPL-3.0-or-later
//
// Output paths in the session file (ADR-0060, format 25; ADR-0273, format
// 30), kept out of session_file.cpp, which is over the size the
// code-structure rule allows.
#include <cstdint>

#include "session_migrations.h"

namespace sonora::model::detail {

namespace {

// An integer key from 0 to `max`, or the refusal.
std::string small(const json::Value& v, std::int64_t max, std::int64_t& out) {
    std::int64_t n = 0;
    if (!v.is_number() || !v.is_integer_lexeme() || !v.to_int64(n) || n < 0 || n > max) {
        return std::string("must be an integer from 0 to ") + std::to_string(max);
    }
    out = n;
    return {};
}

}  // namespace

// Nothing is filled in: a version 29 path is a stereo pair from an even
// output, which is what a file without the keys means. A file at 29 or
// lower that holds them, or an odd start, is refused, as a reader of that
// version would.
bool v29_to_v30(json::Value& root, std::vector<Repair>&, std::string& error) {
    const json::Value* list = root.is_object() ? root.find("buses") : nullptr;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const json::Value& b = list->items()[i];
        if (!b.is_object()) continue;
        const std::string at = "buses[" + std::to_string(i) + "]";
        for (const char* key : {"hardware_width", "implicit"}) {
            if (b.find(key) != nullptr) {
                error = at + " has \"" + key + "\", which version 29 does not define";
                return false;
            }
        }
        const json::Value* first = b.find("hardware");
        std::int64_t n = 0;
        if (first != nullptr && first->is_number() && first->to_int64(n) && n % 2 != 0) {
            error = at + ".hardware: version 29 starts a path on an odd output only";
            return false;
        }
    }
    return true;
}

std::string read_bus_path(const json::Value& v, Bus& b, std::string& where) {
    const json::Value* first = v.find("hardware");
    const json::Value* width = v.find("hardware_width");
    const json::Value* implicit = v.find("implicit");
    if (first == nullptr) {
        if (width == nullptr && implicit == nullptr) return {};
        where = width != nullptr ? "hardware_width" : "implicit";
        return "is only on an output path";
    }
    std::int64_t n = 0;
    where = "hardware";
    std::string why = small(*first, kMaxOutputChannels - 1, n);
    if (!why.empty()) return why;
    b.hardware = static_cast<std::uint16_t>(n);
    if (width != nullptr) {
        where = "hardware_width";
        why = small(*width, 2, n);
        if (!why.empty()) return why;
        // 2 is the default and so never written.
        if (n != 1) return "is 1, or left out for a stereo path";
        b.hardware_width = 1;
    }
    if (b.hardware + b.hardware_width > kMaxOutputChannels) {
        where = "hardware";
        return "a stereo path starts at most on output " +
               std::to_string(kMaxOutputChannels - 1);
    }
    if (implicit != nullptr) {
        where = "implicit";
        if (!implicit->is_bool() || !implicit->as_bool()) return "is true, or left out";
        b.implicit = true;
    }
    where.clear();
    return {};
}

void write_bus_path(const Bus& b, json::Value& v) {
    if (b.hardware == kNoHardwareOut) return;
    v.set("hardware", json::Value::integer(b.hardware));
    if (b.hardware_width != 2) v.set("hardware_width", json::Value::integer(b.hardware_width));
    if (b.implicit) v.set("implicit", json::Value::boolean(true));
}

}  // namespace sonora::model::detail
