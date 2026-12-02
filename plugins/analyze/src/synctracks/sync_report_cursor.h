// SPDX-License-Identifier: GPL-3.0-or-later
//
// Internal to the Sync Tracks report: the strict reader's cursor, shared by
// the v1 body (sync_report.cpp) and the Phase 2 block (sync_report_phase2.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/analyze/sync_tracks_phase2.h"
#include "sonora/json/json.h"

namespace sonora::analyze::report_detail {

using json::Value;

inline Value num(double v) { return Value::number_float(static_cast<float>(v)); }

inline bool finite01(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }

// The reader's cursor over one object: every key it asks for is marked, so
// the unknown ones are found at the end.
struct Obj {
    const Value& v;
    std::string where;
    std::string& error;
    std::vector<std::string> seen;

    const Value* get(const char* key) {
        seen.emplace_back(key);
        const Value* f = v.find(key);
        if (!f) error = "sync report: " + where + "'" + key + "' missing";
        return f;
    }
    bool i64(const char* key, std::int64_t& out) {
        const Value* f = get(key);
        if (!f) return false;
        if (!f->is_number() || !f->to_int64(out)) return error = "sync report: " + where + "'" + key + "' is not an integer", false;
        return true;
    }
    bool dbl(const char* key, double& out) {
        const Value* f = get(key);
        if (!f) return false;
        if (!f->is_number() || !f->to_double(out) || !std::isfinite(out))
            return error = "sync report: " + where + "'" + key + "' is not a finite number", false;
        return true;
    }
    bool boolean(const char* key, bool& out) {
        const Value* f = get(key);
        if (!f) return false;
        if (!f->is_bool()) return error = "sync report: " + where + "'" + key + "' is not a boolean", false;
        out = f->as_bool();
        return true;
    }
    bool str(const char* key, std::string& out) {
        const Value* f = get(key);
        if (!f) return false;
        if (!f->is_string()) return error = "sync report: " + where + "'" + key + "' is not a string", false;
        out = f->text();
        return true;
    }
    const Value* array(const char* key) {
        const Value* f = get(key);
        if (f && !f->is_array()) {
            error = "sync report: " + where + "'" + key + "' is not an array";
            return nullptr;
        }
        return f;
    }
    bool no_unknown() {
        for (const auto& m : v.members())
            if (std::find(seen.begin(), seen.end(), m.first) == seen.end())
                return error = "sync report: " + where + "unknown key '" + m.first + "'", false;
        return true;
    }
};

Value phase2_json(const SyncPhase2& p);
bool read_phase2(const Value& v, SyncPhase2& out, std::string& error);

}  // namespace sonora::analyze::report_detail
