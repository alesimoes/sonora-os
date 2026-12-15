#include "session_file_internal.h"

namespace sonora::model::sfio {

// --- reading ----------------------------------------------------------------

std::string index_path(const std::string& path, std::size_t i) {
    return path + "[" + std::to_string(i) + "]";
}

std::string key_path(const std::string& path, const char* key) {
    return path.empty() ? std::string(key) : path + "." + key;
}

// Finds the node a checker's relative path ("regions[3]", "tempo[1]",
// "transport.loop") names, so its error can carry a line.

const Value* node_at(const Value* base, const std::string& where) {
    std::size_t i = 0;
    while (base != nullptr && i < where.size()) {
        if (where[i] == '.') {
            ++i;
            continue;
        }
        if (where[i] == '[') {
            const std::size_t close = where.find(']', i);
            const std::size_t n = std::stoul(where.substr(i + 1, close - i - 1));
            base = base->is_array() && n < base->items().size() ? &base->items()[n]
                                                                : nullptr;
            i = close + 1;
            continue;
        }
        const std::size_t end = where.find_first_of(".[", i);
        const std::string key = where.substr(i, end == std::string::npos ? end : end - i);
        base = base->is_object() ? base->find(key) : nullptr;
        i = end == std::string::npos ? where.size() : end;
    }
    return base;
}

bool read_settings(Reader& rd, const Value& root, SessionSettings& s) {
    if (!rd.text(root, "", "name", s.name)) return false;
    std::int64_t rate = 0;
    if (!rd.integer(root, "", "sample_rate", 0xFFFFFFFF, rate)) return false;
    s.sample_rate = static_cast<std::uint32_t>(rate);
    if (!rd.choice(root, "", "audio_format", kFormats, s.audio_format)) return false;

    const Value& tc = *root.find("timecode");
    if (!rd.keys(tc, "timecode", {"origin", "fps"})) return false;
    if (!rd.integer(tc, "timecode", "origin", kMaxInteger, s.timecode.origin)) return false;
    if (!rd.choice(tc, "timecode", "fps", kFps, s.timecode.fps)) return false;

    const Value* tempo = nullptr;
    if (!rd.array(root, "", "tempo", tempo)) return false;
    s.tempo.clear();
    for (std::size_t i = 0; i < tempo->items().size(); ++i) {
        const Value& e = tempo->items()[i];
        const std::string p = index_path("tempo", i);
        if (!rd.keys(e, p, {"at", "bpm", "meter"})) return false;
        TempoEntry t;
        if (!rd.frames(e, p, "at", t.at)) return false;
        if (!rd.real(e, p, "bpm", t.bpm)) return false;
        const Value& m = *e.find("meter");
        std::array<Frames, 2> meter{};
        if (!rd.range(e, p, "meter", meter)) return false;
        if (meter[0] > 0xFFFF || meter[1] > 0xFFFF) {
            return rd.fail(m, p + ".meter", "must be two counts from 1 to 65535");
        }
        t.meter = {{static_cast<std::uint32_t>(meter[0]),
                    static_cast<std::uint32_t>(meter[1])}};
        s.tempo.push_back(t);
    }

    const Value& tr = *root.find("transport");
    if (!rd.keys(tr, "transport",
                 {"loop", "punch", "pre_roll", "post_roll", "punch_crossfade",
                  "count_off_bars", "loop_playback", "loop_record", "input_only", "rolls_on",
                  "quick_punch"})) {
        return false;
    }
    if (!rd.range(tr, "transport", "loop", s.transport.loop)) return false;
    if (!rd.range(tr, "transport", "punch", s.transport.punch)) return false;
    if (!rd.frames(tr, "transport", "pre_roll", s.transport.pre_roll)) return false;
    if (!rd.frames(tr, "transport", "post_roll", s.transport.post_roll)) return false;
    if (!rd.frames(tr, "transport", "punch_crossfade", s.transport.punch_crossfade)) {
        return false;
    }
    std::int64_t bars = 0;
    if (!rd.integer(tr, "transport", "count_off_bars", kMaxCountOffBars, bars)) return false;
    if (bars < 1) return rd.fail(*tr.find("count_off_bars"), "transport.count_off_bars",
                                 "must be from 1 to " + std::to_string(kMaxCountOffBars));
    s.transport.count_off_bars = static_cast<std::uint32_t>(bars);
    if (!rd.flag(tr, "transport", "loop_playback", s.transport.loop_playback)) return false;
    if (!rd.flag(tr, "transport", "loop_record", s.transport.loop_record)) return false;
    if (!rd.flag(tr, "transport", "input_only", s.transport.input_only)) return false;
    if (!rd.flag(tr, "transport", "rolls_on", s.transport.rolls_on)) return false;
    if (!rd.flag(tr, "transport", "quick_punch", s.transport.quick_punch)) return false;
    if (!rd.text(root, "", "session_id", s.session_id)) return false;
    const Value* left = nullptr;
    if (!rd.array(root, "", "left_takes", left)) return false;
    s.left_takes.clear();
    for (std::size_t i = 0; i < left->items().size(); ++i) {
        const Value& e = left->items()[i];
        if (!e.is_string()) return rd.fail(e, index_path("left_takes", i), "must be a string");
        s.left_takes.push_back(e.text());
    }
    if (const Value* key = root.find("key")) {
        if (!key->is_string() || !read_canonical_key(key->text(), s.key)) {
            return rd.fail(*key, "key", "must be a tonic and a mode, as \"A minor\" or \"C# major\"");
        }
    }
    if (const Value* click = root.find("click")) {
        std::string where;
        const std::string why = detail::read_click_bus(*click, s.click, where);
        if (!why.empty()) return rd.fail(*click, where.empty() ? "click" : "click." + where, why);
    }
    std::string where;
    return rd.checked(detail::settings_problem(s, where), root, "", where);
}

// The Master's lanes, "automation", are read_master_automation's.
bool read_bus(Reader& rd, const Value& root, MonitorBus& b) {
    const Value& v = *root.find("monitor_bus");
    const std::string p = "monitor_bus";
    // Its "inserts" are read_master_automation's, beside its lanes.
    if (!rd.keys(v, p, {"outputs", "gain_db", "pan_law_db", "automation", "automation_mode"},
                 {"inserts"})) {
        return false;
    }
    std::array<Frames, 2> outs{};
    if (!rd.range(v, p, "outputs", outs)) return false;
    if (outs[0] > 0xFFFF || outs[1] > 0xFFFF) {
        return rd.fail(*v.find("outputs"), p + ".outputs",
                       "must be two channel indices from 0 to 65535");
    }
    b.outputs = {{static_cast<std::uint16_t>(outs[0]), static_cast<std::uint16_t>(outs[1])}};
    if (!rd.real(v, p, "gain_db", b.gain_db)) return false;
    if (!rd.real(v, p, "pan_law_db", b.pan_law_db)) return false;
    if (!rd.choice(v, p, "automation_mode", kAutomationModes, b.automation)) return false;
    std::string where;
    const std::string why = detail::bus_problem(b, where);
    if (where == "automation") where = "automation_mode";
    return rd.checked(why, v, p, where);
}

bool read_sources(Reader& rd, const Value& root, SourcePool& pool) {
    const Value* list = nullptr;
    if (!rd.array(root, "", "sources", list)) return false;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path("sources", i);
        if (!v.is_object()) return rd.fail(v, p, "must be an object");
        Source s;
        if (v.find("kind") == nullptr) {
            return rd.fail(v, p, "missing required key \"kind\"");
        }
        if (!rd.choice(v, p, "kind", kKinds, s.kind)) return false;
        const bool recorded = s.kind == SourceKind::Recorded;
        const bool ok =
            recorded ? rd.keys(v, p,
                               {"id", "path", "channels", "length", "format",
                                "time_reference", "kind", "take", "recorded_on_track",
                                "latency_compensation"},
                               {"umid"})
                     : rd.keys(v, p,
                               {"id", "path", "channels", "length", "format",
                                "time_reference", "kind"},
                               {"umid"});
        if (!ok) return false;
        if (!rd.id(v, p, "id", s.id)) return false;
        if (!rd.text(v, p, "path", s.path)) return false;
        if (!rd.small(v, p, "channels", s.channels)) return false;
        if (!rd.frames(v, p, "length", s.length)) return false;
        if (!rd.choice(v, p, "format", kFormats, s.format)) return false;
        if (!rd.integer(v, p, "time_reference", kMaxInteger, s.time_reference)) return false;
        if (v.find("umid") != nullptr && !rd.text(v, p, "umid", s.umid)) return false;
        if (recorded) {
            if (!rd.integer(v, p, "take", kMaxInteger, s.take)) return false;
            if (!rd.id(v, p, "recorded_on_track", s.recorded_on_track)) return false;
            if (!rd.frames(v, p, "latency_compensation", s.latency_compensation)) {
                return false;
            }
        }
        if (!rd.checked(detail::source_problem(s), v, p, "")) return false;
        if (!pool.sources.empty() && s.id <= pool.sources.back().id) {
            return rd.fail(v, p + ".id", "sources must be sorted by id");
        }
        if (!rd.claim(s.id, v, p)) return false;
        pool.sources.push_back(std::move(s));
    }
    return true;
}

bool read_midi_sources(Reader& rd, const Value& root, SourcePool& pool) {
    const Value* list = nullptr;
    if (!rd.array(root, "", "midi_sources", list)) return false;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path("midi_sources", i);
        if (!v.is_object()) return rd.fail(v, p, "must be an object");
        MidiSource s;
        if (v.find("kind") == nullptr) return rd.fail(v, p, "missing required key \"kind\"");
        if (!rd.choice(v, p, "kind", kKinds, s.kind)) return false;
        const bool recorded = s.kind == SourceKind::Recorded;
        const bool ok =
            recorded ? rd.keys(v, p,
                               {"id", "path", "length", "events", "time_reference", "kind",
                                "take", "recorded_on_track", "latency_compensation"})
                     : rd.keys(v, p, {"id", "path", "length", "events", "time_reference", "kind"});
        if (!ok) return false;
        std::int64_t events = 0;
        if (!rd.id(v, p, "id", s.id)) return false;
        if (!rd.text(v, p, "path", s.path)) return false;
        if (!rd.frames(v, p, "length", s.length)) return false;
        if (!rd.integer(v, p, "events", kMaxInteger, events)) return false;
        s.events = static_cast<std::uint64_t>(events);
        if (!rd.integer(v, p, "time_reference", kMaxInteger, s.time_reference)) return false;
        if (recorded) {
            if (!rd.integer(v, p, "take", kMaxInteger, s.take)) return false;
            if (!rd.id(v, p, "recorded_on_track", s.recorded_on_track)) return false;
            if (!rd.frames(v, p, "latency_compensation", s.latency_compensation)) return false;
        }
        if (!rd.checked(detail::midi_source_problem(s), v, p, "")) return false;
        if (!pool.midi_sources.empty() && s.id <= pool.midi_sources.back().id) {
            return rd.fail(v, p + ".id", "midi_sources must be sorted by id");
        }
        if (!rd.claim(s.id, v, p)) return false;
        pool.midi_sources.push_back(std::move(s));
    }
    return true;
}

}  // namespace sonora::model::sfio
