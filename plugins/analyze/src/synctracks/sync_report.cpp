// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <utility>

#include "sonora/analyze/sync_tracks_report.h"
#include "sonora/json/json.h"

namespace sonora::analyze {

namespace {

using json::Value;

Value num(double v) { return Value::number_float(static_cast<float>(v)); }

bool finite01(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }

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

Value segment_json(const SyncSegment& s) {
    Value o = Value::object();
    o.set("start", Value::integer(s.start));
    o.set("offset", Value::integer(s.offset));
    o.set("confidence", num(s.confidence));
    o.set("matches", Value::integer(s.matches));
    return o;
}

Value join_json(const SyncJoin& j) {
    Value o = Value::object();
    o.set("at", Value::integer(j.at));
    o.set("left_offset", Value::integer(j.left_offset));
    o.set("right_offset", Value::integer(j.right_offset));
    o.set("crossfade", Value::integer(j.crossfade));
    o.set("shape", Value::string(j.shape == SyncFade::s_curve ? "s_curve" : j.shape == SyncFade::linear ? "linear" : "equal_power"));
    o.set("transient", Value::boolean(j.transient));
    o.set("level_db", num(j.level_db));
    o.set("jump", num(j.jump));
    return o;
}

Value unit_json(const SyncUnit& u) {
    Value o = Value::object();
    o.set("name", Value::string(u.name));
    Value ids = Value::array();
    for (auto id : u.track_ids) ids.push(Value::integer(static_cast<std::int64_t>(id)));
    o.set("track_ids", std::move(ids));
    o.set("reference", Value::boolean(u.reference));
    o.set("applied", Value::boolean(u.applied));
    o.set("reason", Value::string(u.reason));
    o.set("confidence", num(u.confidence));
    o.set("onsets", Value::integer(u.onsets));
    Value segs = Value::array();
    for (const auto& s : u.segments) segs.push(segment_json(s));
    o.set("segments", std::move(segs));
    Value joins = Value::array();
    for (const auto& j : u.joins) joins.push(join_json(j));
    o.set("joins", std::move(joins));
    return o;
}

bool read_segment(const Value& v, SyncSegment& s, std::string& error) {
    if (!v.is_object()) return error = "sync report: a segment is not an object", false;
    Obj o{v, "segment ", error, {}};
    std::int64_t matches = 0;
    if (!o.i64("start", s.start) || !o.i64("offset", s.offset) || !o.dbl("confidence", s.confidence) ||
        !o.i64("matches", matches))
        return false;
    s.matches = static_cast<int>(matches);
    return o.no_unknown();
}

bool read_join(const Value& v, SyncJoin& j, std::string& error) {
    if (!v.is_object()) return error = "sync report: a join is not an object", false;
    Obj o{v, "join ", error, {}};
    std::string shape;
    if (!o.i64("at", j.at) || !o.i64("left_offset", j.left_offset) || !o.i64("right_offset", j.right_offset) ||
        !o.i64("crossfade", j.crossfade) || !o.str("shape", shape) || !o.boolean("transient", j.transient) ||
        !o.dbl("level_db", j.level_db) || !o.dbl("jump", j.jump))
        return false;
    if (shape == "linear") j.shape = SyncFade::linear;
    else if (shape == "equal_power") j.shape = SyncFade::equal_power;
    else if (shape == "s_curve") j.shape = SyncFade::s_curve;
    else return error = "sync report: join 'shape' unknown", false;
    return o.no_unknown();
}

bool read_unit(const Value& v, SyncUnit& u, std::string& error) {
    if (!v.is_object()) return error = "sync report: a unit is not an object", false;
    Obj o{v, "unit ", error, {}};
    std::int64_t onsets = 0;
    if (!o.str("name", u.name) || !o.boolean("reference", u.reference) || !o.boolean("applied", u.applied) ||
        !o.str("reason", u.reason) || !o.dbl("confidence", u.confidence) || !o.i64("onsets", onsets))
        return false;
    u.onsets = static_cast<int>(onsets);
    const Value* ids = o.array("track_ids");
    const Value* segs = ids ? o.array("segments") : nullptr;
    const Value* joins = segs ? o.array("joins") : nullptr;
    if (!joins) return false;
    for (const Value& i : ids->items()) {
        std::int64_t id = 0;
        if (!i.is_number() || !i.to_int64(id) || id <= 0) return error = "sync report: a track id is not positive", false;
        u.track_ids.push_back(static_cast<std::uint64_t>(id));
    }
    for (const Value& s : segs->items()) {
        u.segments.emplace_back();
        if (!read_segment(s, u.segments.back(), error)) return false;
    }
    for (const Value& j : joins->items()) {
        u.joins.emplace_back();
        if (!read_join(j, u.joins.back(), error)) return false;
    }
    return o.no_unknown();
}

bool unit_valid(const SyncUnit& u, std::string& why) {
    const std::string at = "unit '" + u.name + "': ";
    if (u.track_ids.empty()) return why = at + "no track", false;
    if (!finite01(u.confidence)) return why = at + "confidence out of range", false;
    if (u.applied && u.segments.empty()) return why = at + "applied with no segment", false;
    if (!u.segments.empty() && u.joins.size() + 1 != u.segments.size())
        return why = at + "joins do not sit between the segments", false;
    for (std::size_t i = 0; i < u.segments.size(); ++i) {
        const SyncSegment& s = u.segments[i];
        if (!finite01(s.confidence) || s.matches < 0) return why = at + "segment figures out of range", false;
        if (i == 0 ? s.start != 0 : s.start <= u.segments[i - 1].start)
            return why = at + "segments not sorted from 0", false;
    }
    for (std::size_t i = 0; i < u.joins.size(); ++i) {
        const SyncJoin& j = u.joins[i];
        if (j.crossfade <= 0 || !std::isfinite(j.level_db) || !std::isfinite(j.jump) || j.jump < 0.0)
            return why = at + "join figures out of range", false;
        if (j.left_offset != u.segments[i].offset || j.right_offset != u.segments[i + 1].offset)
            return why = at + "join offsets differ from its segments'", false;
        if (i > 0 && j.at <= u.joins[i - 1].at) return why = at + "joins not sorted", false;
    }
    return true;
}

}  // namespace

bool sync_report_valid(const SyncReport& r, std::string& why) {
    if (r.sample_rate == 0 || r.frames < 0) return why = "sync report: sample rate or length out of range", false;
    if (r.reference_mode != "auto" && r.reference_mode != "grid" && r.reference_mode != "track")
        return why = "sync report: reference mode unknown", false;
    if (!std::isfinite(r.bpm) || r.bpm < 0.0 || !finite01(r.bpm_confidence) || !std::isfinite(r.session_bpm) ||
        !finite01(r.key_confidence))
        return why = "sync report: tempo or key figures out of range", false;
    if (!std::is_sorted(r.beats.begin(), r.beats.end())) return why = "sync report: beats unsorted", false;
    for (const auto& u : r.units)
        if (!unit_valid(u, why)) return false;
    return true;
}

bool sync_report_to_json(const SyncReport& r, std::string& out, std::string& error) {
    if (!sync_report_valid(r, error)) return false;
    Value root = Value::object();
    root.set("pass", Value::string("sync-tracks"));
    root.set("schema", Value::integer(kSyncReportSchema));
    root.set("sample_rate", Value::integer(r.sample_rate));
    root.set("frames", Value::integer(r.frames));
    root.set("reference_mode", Value::string(r.reference_mode));
    root.set("tempo_found", Value::boolean(r.tempo_found));
    root.set("bpm", num(r.bpm));
    root.set("bpm_confidence", num(r.bpm_confidence));
    root.set("session_bpm", num(r.session_bpm));
    root.set("key", Value::string(r.key));
    root.set("key_confidence", num(r.key_confidence));
    Value beats = Value::array();
    for (auto b : r.beats) beats.push(Value::integer(b));
    root.set("beats", std::move(beats));
    Value units = Value::array();
    for (const auto& u : r.units) units.push(unit_json(u));
    root.set("units", std::move(units));
    return json::write(root, out, error);
}

bool parse_sync_report(std::string_view text, SyncReport& out, std::string& error) {
    Value root;
    json::Error jerr;
    if (!json::parse(text, root, jerr)) {
        error = "sync report: " + jerr.message + " at line " + std::to_string(jerr.line);
        return false;
    }
    if (!root.is_object()) return error = "sync report: not an object", false;
    Obj o{root, "", error, {}};
    std::string pass;
    std::int64_t schema = 0, rate = 0;
    if (!o.str("pass", pass)) return false;
    if (pass != "sync-tracks") return error = "sync report: 'pass' is not \"sync-tracks\"", false;
    if (!o.i64("schema", schema)) return false;
    if (schema != kSyncReportSchema)
        return error = "sync report: schema " + std::to_string(schema) + " is not supported", false;
    SyncReport r;
    if (!o.i64("sample_rate", rate) || !o.i64("frames", r.frames) || !o.str("reference_mode", r.reference_mode) ||
        !o.boolean("tempo_found", r.tempo_found) || !o.dbl("bpm", r.bpm) ||
        !o.dbl("bpm_confidence", r.bpm_confidence) || !o.dbl("session_bpm", r.session_bpm) ||
        !o.str("key", r.key) || !o.dbl("key_confidence", r.key_confidence))
        return false;
    if (rate <= 0 || rate > 0xFFFFFFFFll) return error = "sync report: 'sample_rate' out of range", false;
    r.sample_rate = static_cast<std::uint32_t>(rate);
    const Value* beats = o.array("beats");
    const Value* units = beats ? o.array("units") : nullptr;
    if (!units) return false;
    for (const Value& b : beats->items()) {
        std::int64_t f = 0;
        if (!b.is_number() || !b.to_int64(f)) return error = "sync report: a beat is not an integer", false;
        r.beats.push_back(f);
    }
    for (const Value& u : units->items()) {
        r.units.emplace_back();
        if (!read_unit(u, r.units.back(), error)) return false;
    }
    if (!o.no_unknown() || !sync_report_valid(r, error)) return false;
    out = std::move(r);
    return true;
}

void sync_unit_offsets_ms(const SyncUnit& u, std::uint32_t rate, double& median_ms, double& max_ms) {
    median_ms = max_ms = 0.0;
    if (u.segments.empty() || rate == 0) return;
    std::vector<double> v;
    for (const auto& s : u.segments) v.push_back(1000.0 * double(s.offset) / double(rate));
    for (double x : v) max_ms = std::max(max_ms, std::fabs(x));
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
    median_ms = v[v.size() / 2];
}

}  // namespace sonora::analyze
