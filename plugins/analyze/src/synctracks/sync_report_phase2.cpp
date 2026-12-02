// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Phase 2 block of the Sync Tracks report (design 18.8): writer and
// strict reader. Key names follow 18.8; every key is required and typed,
// an unknown one is refused, as in the v1 body.
#include <cmath>
#include <string>
#include <utility>

#include "sonora/analyze/sync_tracks_report.h"
#include "sync_report_cursor.h"

namespace sonora::analyze {

namespace report_detail {

namespace {

bool int_of(Obj& o, const char* key, int& out) {
    std::int64_t v = 0;
    if (!o.i64(key, v)) return false;
    if (v < -2147483647ll || v > 2147483647ll)
        return o.error = "sync report: " + o.where + "'" + key + "' out of range", false;
    out = static_cast<int>(v);
    return true;
}

bool id_of(Obj& o, const char* key, std::uint64_t& out, bool zero_ok) {
    std::int64_t v = 0;
    if (!o.i64(key, v)) return false;
    if (v < 0 || (!zero_ok && v == 0))
        return o.error = "sync report: " + o.where + "'" + key + "' is not a track id", false;
    out = static_cast<std::uint64_t>(v);
    return true;
}

Value track_json(const SyncDrumTrack& t) {
    Value o = Value::object();
    o.set("id", Value::integer(static_cast<std::int64_t>(t.id)));
    o.set("role", Value::string(t.role));
    o.set("in_kit", Value::boolean(t.in_kit));
    o.set("linked_to", Value::integer(static_cast<std::int64_t>(t.linked_to)));
    return o;
}

Value window_json(const SyncTempoWindow& w) {
    Value o = Value::object();
    o.set("from_bar", Value::integer(w.from_bar));
    o.set("to_bar", Value::integer(w.to_bar));
    o.set("from_frame", Value::integer(w.from_frame));
    o.set("to_frame", Value::integer(w.to_frame));
    o.set("bpm", num(w.bpm));
    o.set("confidence", num(w.confidence));
    o.set("hits", Value::integer(w.hits));
    return o;
}

Value kit_json(const SyncKitFigures& k) {
    Value o = Value::object();
    o.set("preset", Value::string(k.preset));
    o.set("hits_moved", Value::integer(k.hits_moved));
    o.set("hits_total", Value::integer(k.hits_total));
    o.set("largest_shift_ms", num(k.largest_shift_ms));
    o.set("skipped_joins", Value::integer(k.skipped_joins));
    o.set("worst_level_db", num(k.worst_level_db));
    o.set("worst_jump", num(k.worst_jump));
    o.set("worst_kink", num(k.worst_kink));
    return o;
}

Value runover_json(const SyncRunOver& r) {
    Value o = Value::object();
    o.set("frame", Value::integer(r.frame));
    o.set("bar", Value::integer(r.bar));
    o.set("beat", Value::integer(r.beat));
    o.set("kind", Value::string(r.kind));
    o.set("on_body", Value::boolean(r.on_body));
    o.set("interval_ms", num(r.interval_ms));
    o.set("grid_ms", num(r.grid_ms));
    o.set("outcome", Value::string(r.outcome));
    return o;
}

Value entry_json(const SyncTempoEntry& e) {
    Value o = Value::object();
    o.set("at", Value::integer(e.at));
    // The model's bpm is a 32-bit float: written as one, read back equal.
    o.set("bpm", num(e.bpm));
    Value m = Value::array();
    m.push(Value::integer(e.meter[0]));
    m.push(Value::integer(e.meter[1]));
    o.set("meter", std::move(m));
    return o;
}

bool read_track(const Value& v, SyncDrumTrack& t, std::string& error) {
    if (!v.is_object()) return error = "sync report: a drum track is not an object", false;
    Obj o{v, "drum track ", error, {}};
    if (!id_of(o, "id", t.id, false) || !o.str("role", t.role) || !o.boolean("in_kit", t.in_kit) ||
        !id_of(o, "linked_to", t.linked_to, true))
        return false;
    return o.no_unknown();
}

bool read_window(const Value& v, SyncTempoWindow& w, std::string& error) {
    if (!v.is_object()) return error = "sync report: a window is not an object", false;
    Obj o{v, "window ", error, {}};
    if (!int_of(o, "from_bar", w.from_bar) || !int_of(o, "to_bar", w.to_bar) || !o.i64("from_frame", w.from_frame) ||
        !o.i64("to_frame", w.to_frame) || !o.dbl("bpm", w.bpm) || !o.dbl("confidence", w.confidence) ||
        !int_of(o, "hits", w.hits))
        return false;
    return o.no_unknown();
}

bool read_kit(const Value& v, SyncKitFigures& k, std::string& error) {
    if (!v.is_object()) return error = "sync report: 'kit' is not an object", false;
    Obj o{v, "kit ", error, {}};
    if (!o.str("preset", k.preset) || !int_of(o, "hits_moved", k.hits_moved) || !int_of(o, "hits_total", k.hits_total) ||
        !o.dbl("largest_shift_ms", k.largest_shift_ms) || !int_of(o, "skipped_joins", k.skipped_joins) ||
        !o.dbl("worst_level_db", k.worst_level_db) || !o.dbl("worst_jump", k.worst_jump) ||
        !o.dbl("worst_kink", k.worst_kink))
        return false;
    return o.no_unknown();
}

bool read_runover(const Value& v, SyncRunOver& r, std::string& error) {
    if (!v.is_object()) return error = "sync report: a run-over is not an object", false;
    Obj o{v, "run-over ", error, {}};
    if (!o.i64("frame", r.frame) || !int_of(o, "bar", r.bar) || !int_of(o, "beat", r.beat) || !o.str("kind", r.kind) ||
        !o.boolean("on_body", r.on_body) || !o.dbl("interval_ms", r.interval_ms) || !o.dbl("grid_ms", r.grid_ms) ||
        !o.str("outcome", r.outcome))
        return false;
    return o.no_unknown();
}

bool read_entry(const Value& v, SyncTempoEntry& e, std::string& error) {
    if (!v.is_object()) return error = "sync report: a tempo entry is not an object", false;
    Obj o{v, "tempo entry ", error, {}};
    if (!o.i64("at", e.at) || !o.dbl("bpm", e.bpm)) return false;
    const Value* m = o.array("meter");
    if (!m) return false;
    if (m->items().size() != 2) return error = "sync report: tempo entry 'meter' is not two numbers", false;
    for (std::size_t i = 0; i < 2; ++i) {
        std::int64_t n = 0;
        if (!m->items()[i].is_number() || !m->items()[i].to_int64(n) || n <= 0 || n > 64)
            return error = "sync report: tempo entry 'meter' out of range", false;
        e.meter[i] = static_cast<std::uint32_t>(n);
    }
    return o.no_unknown();
}

template <class T, class F>
bool read_list(const Value* arr, std::vector<T>& out, F read, std::string& error) {
    for (const Value& item : arr->items()) {
        out.emplace_back();
        if (!read(item, out.back(), error)) return false;
    }
    return true;
}

}  // namespace

Value phase2_json(const SyncPhase2& p) {
    Value o = Value::object();
    Value drums = Value::object();
    Value tracks = Value::array();
    for (const auto& t : p.tracks) tracks.push(track_json(t));
    drums.set("tracks", std::move(tracks));
    drums.set("backbone_hits", Value::integer(p.backbone_hits));
    drums.set("ghost_hits", Value::integer(p.ghost_hits));
    drums.set("scatter_ms", num(p.scatter_ms));
    o.set("drums", std::move(drums));
    Value windows = Value::array();
    for (const auto& w : p.windows) windows.push(window_json(w));
    o.set("windows", std::move(windows));
    Value beats = Value::array();
    for (auto b : p.beats) beats.push(Value::integer(b));
    o.set("beats", std::move(beats));
    o.set("kit", kit_json(p.kit));
    Value runovers = Value::array();
    for (const auto& r : p.runovers) runovers.push(runover_json(r));
    o.set("runovers", std::move(runovers));
    Value map = Value::object();
    Value entries = Value::array();
    for (const auto& e : p.tempo_entries) entries.push(entry_json(e));
    map.set("entries", std::move(entries));
    map.set("written", Value::boolean(p.tempo_written));
    o.set("tempo_map", std::move(map));
    return o;
}

bool read_phase2(const Value& v, SyncPhase2& out, std::string& error) {
    if (!v.is_object()) return error = "sync report: 'phase2' is not an object", false;
    Obj o{v, "phase2 ", error, {}};
    SyncPhase2 p;
    const Value* drums = o.get("drums");
    if (!drums) return false;
    if (!drums->is_object()) return error = "sync report: 'drums' is not an object", false;
    Obj d{*drums, "drums ", error, {}};
    const Value* tracks = d.array("tracks");
    if (!tracks || !read_list(tracks, p.tracks, read_track, error)) return false;
    if (!int_of(d, "backbone_hits", p.backbone_hits) || !int_of(d, "ghost_hits", p.ghost_hits) ||
        !d.dbl("scatter_ms", p.scatter_ms) || !d.no_unknown())
        return false;
    const Value* windows = o.array("windows");
    if (!windows || !read_list(windows, p.windows, read_window, error)) return false;
    const Value* beats = o.array("beats");
    if (!beats) return false;
    for (const Value& b : beats->items()) {
        std::int64_t f = 0;
        if (!b.is_number() || !b.to_int64(f)) return error = "sync report: a phase2 beat is not an integer", false;
        p.beats.push_back(f);
    }
    const Value* kit = o.get("kit");
    if (!kit || !read_kit(*kit, p.kit, error)) return false;
    const Value* runovers = o.array("runovers");
    if (!runovers || !read_list(runovers, p.runovers, read_runover, error)) return false;
    const Value* map = o.get("tempo_map");
    if (!map) return false;
    if (!map->is_object()) return error = "sync report: 'tempo_map' is not an object", false;
    Obj m{*map, "tempo_map ", error, {}};
    const Value* entries = m.array("entries");
    if (!entries || !read_list(entries, p.tempo_entries, read_entry, error)) return false;
    if (!m.boolean("written", p.tempo_written) || !m.no_unknown()) return false;
    if (!o.no_unknown()) return false;
    out = std::move(p);
    return true;
}

}  // namespace report_detail

namespace {

bool known_preset(const std::string& s) { return s == "minimal" || s == "natural" || s == "tight"; }

bool windows_valid(const std::vector<SyncTempoWindow>& ws, std::string& why) {
    for (std::size_t i = 0; i < ws.size(); ++i) {
        const auto& w = ws[i];
        if (w.from_bar < 1 || w.to_bar < w.from_bar || w.to_frame <= w.from_frame || !std::isfinite(w.bpm) ||
            w.bpm <= 0.0 || !report_detail::finite01(w.confidence) || w.hits < 0)
            return why = "sync report: a tempo window is out of range", false;
        // Windows tile the song: the next starts on the bar and frame this one ends.
        if (i > 0 && (w.from_bar != ws[i - 1].to_bar + 1 || w.from_frame != ws[i - 1].to_frame))
            return why = "sync report: tempo windows are not contiguous", false;
    }
    return true;
}

}  // namespace

bool sync_phase2_valid(const SyncPhase2& p, std::string& why) {
    for (const auto& t : p.tracks)
        if (t.id == 0 || t.role.empty() || t.linked_to == t.id)
            return why = "sync report: a drum track is out of range", false;
    if (p.backbone_hits < 0 || p.ghost_hits < 0 || !std::isfinite(p.scatter_ms) || p.scatter_ms < 0.0)
        return why = "sync report: drum figures out of range", false;
    if (!windows_valid(p.windows, why)) return false;
    for (std::size_t i = 1; i < p.beats.size(); ++i)
        if (p.beats[i] <= p.beats[i - 1]) return why = "sync report: phase2 beats not increasing", false;
    const auto& k = p.kit;
    if (!known_preset(k.preset) || k.hits_moved < 0 || k.hits_total < k.hits_moved || k.skipped_joins < 0 ||
        !std::isfinite(k.largest_shift_ms) || k.largest_shift_ms < 0.0 || !std::isfinite(k.worst_level_db) ||
        !std::isfinite(k.worst_jump) || !std::isfinite(k.worst_kink))
        return why = "sync report: kit figures out of range", false;
    for (const auto& r : p.runovers)
        if (r.bar < 1 || r.beat < 1 || r.kind.empty() || (r.outcome != "fixed" && r.outcome != "too_close") ||
            !std::isfinite(r.interval_ms) || !std::isfinite(r.grid_ms))
            return why = "sync report: a run-over is out of range", false;
    for (std::size_t i = 0; i < p.tempo_entries.size(); ++i) {
        const auto& e = p.tempo_entries[i];
        if (e.at < 0 || !std::isfinite(e.bpm) || e.bpm <= 0.0 || (i > 0 && e.at <= p.tempo_entries[i - 1].at))
            return why = "sync report: a proposed tempo entry is out of range", false;
    }
    if (!p.tempo_entries.empty() && p.tempo_entries.front().at != 0)
        return why = "sync report: the proposed tempo map does not start at frame 0", false;
    if (p.tempo_written && p.tempo_entries.empty())
        return why = "sync report: the tempo map is marked written but has no entries", false;
    return true;
}

}  // namespace sonora::analyze
