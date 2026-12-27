#include "session_file_internal.h"

#include "sonora/model/audition_params.h"

namespace sonora::model::sfio {

// --- writing ----------------------------------------------------------------

Value integer(std::int64_t n) { return Value::integer(n); }
Value id_value(Id id) { return Value::integer(static_cast<std::int64_t>(id)); }

Value pair(std::int64_t a, std::int64_t b) {
    Value v = Value::array();
    v.push(integer(a));
    v.push(integer(b));
    return v;
}

Value fade_value(const Fade& f) {
    Value v = Value::object();
    v.set("length", integer(f.length));
    v.set("shape", Value::string(name_of(kShapes, f.shape)));
    return v;
}

Value region_value(const Region& r) {
    Value v = Value::object();
    v.set("id", id_value(r.id));
    v.set("name", Value::string(r.name));
    // Only a colour of its own: without the key it wears its track's.
    if (r.colour != kTrackColour) v.set("colour", integer(r.colour));
    v.set("position", integer(r.position));
    v.set("length", integer(r.length));
    Value& src = v.set("source", Value::array());
    for (const SourceRef& c : r.channels) {
        Value& e = src.push(Value::object());
        e.set("id", id_value(c.source));
        e.set("channel", integer(c.channel));
    }
    v.set("source_offset", integer(r.source_offset));
    v.set("gain_db", Value::number_float(r.gain_db));
    // Only a clip with a line: a file without one stays readable by format 18.
    if (!r.gain_line.empty()) {
        Value& line = v.set("gain_line", Value::array());
        for (const GainPoint& g : r.gain_line) {
            Value& e = line.push(Value::object());
            e.set("at", integer(g.at));
            e.set("db", Value::number_float(g.db));
        }
    }
    v.set("mute", Value::boolean(r.mute));
    v.set("fade_in", fade_value(r.fade_in));
    v.set("fade_out", fade_value(r.fade_out));
    // Only a grouped clip: a file without any stays readable by format 23.
    if (r.clip_group != 0) v.set("clip_group", id_value(r.clip_group));
    if (r.loop != 0) v.set("loop", integer(r.loop));
    return v;
}

Value source_value(const Source& s) {
    Value v = Value::object();
    v.set("id", id_value(s.id));
    v.set("path", Value::string(s.path));
    v.set("channels", integer(s.channels));
    v.set("length", integer(s.length));
    v.set("format", Value::string(name_of(kFormats, s.format)));
    v.set("time_reference", integer(s.time_reference));
    if (!s.umid.empty()) v.set("umid", Value::string(s.umid));
    v.set("kind", Value::string(name_of(kKinds, s.kind)));
    if (s.kind == SourceKind::Recorded) {
        v.set("take", integer(s.take));
        v.set("recorded_on_track", id_value(s.recorded_on_track));
        v.set("latency_compensation", integer(s.latency_compensation));
    }
    return v;
}

Value midi_source_value(const MidiSource& s) {
    Value v = Value::object();
    v.set("id", id_value(s.id));
    v.set("path", Value::string(s.path));
    v.set("length", integer(s.length));
    v.set("events", integer(static_cast<std::int64_t>(s.events)));
    v.set("time_reference", integer(s.time_reference));
    v.set("kind", Value::string(name_of(kKinds, s.kind)));
    if (s.kind == SourceKind::Recorded) {
        v.set("take", integer(s.take));
        v.set("recorded_on_track", id_value(s.recorded_on_track));
        v.set("latency_compensation", integer(s.latency_compensation));
    }
    return v;
}

Value port_value(const std::string& port, std::uint8_t channel) {
    Value v = Value::object();
    v.set("port", Value::string(port));
    v.set("channel", integer(channel));
    return v;
}

Value sequence_ref_value(const SequenceFileRef& ref) {
    Value v = Value::object();
    v.set("file", Value::string(ref.file));
    v.set("sha256", Value::string(ref.sha256));
    v.set("bytes", integer(static_cast<std::int64_t>(ref.bytes)));
    v.set("notes", integer(static_cast<std::int64_t>(ref.notes)));
    v.set("events", integer(static_cast<std::int64_t>(ref.events)));
    v.set("sysex", integer(static_cast<std::int64_t>(ref.sysex)));
    return v;
}

// `source` only when there is one.
Value midi_region_value(const MidiRegion& r, SequenceDigests& digests) {
    Value v = Value::object();
    v.set("id", id_value(r.id));
    v.set("name", Value::string(r.name));
    if (r.colour != kTrackColour) v.set("colour", integer(r.colour));
    v.set("position_ticks", integer(r.position));
    v.set("length_ticks", integer(r.length));
    v.set("offset_ticks", integer(r.offset));
    v.set("mute", Value::boolean(r.mute));
    if (r.source != 0) v.set("source", id_value(r.source));
    v.set("data", sequence_ref_value(digests.ref(r.data)));
    return v;
}

// The file holds an insert's structure and values in one object, in the
// order session-format.md lists the keys; `state` only when there is one.
Value insert_value(const Insert& in, const InsertMix& m) {
    Value v = Value::object();
    v.set("id", id_value(in.id));
    v.set("slot", integer(in.slot));
    Value& p = v.set("plugin", Value::object());
    p.set("format", Value::string(name_of(kPluginFormats, in.plugin.format)));
    p.set("id", Value::string(in.plugin.id));
    p.set("name", Value::string(in.plugin.name));
    p.set("version", Value::string(in.plugin.version));
    v.set("active", Value::boolean(in.active));
    // Only when keyed, so an unkeyed session is written as version 25 wrote it.
    if (in.key_bus != 0) v.set("key_bus", id_value(in.key_bus));
    v.set("bypass", Value::boolean(m.bypass));
    Value& params = v.set("params", Value::array());
    for (const ParamValue& pv : m.params) {
        if (is_audition_param(in.plugin, pv.key)) continue;
        Value& e = params.push(Value::object());
        e.set("key", Value::string(pv.key));
        e.set("value", Value::number_float(pv.value));
    }
    if (m.state) {
        Value& s = v.set("state", Value::object());
        s.set("file", Value::string(m.state->file));
        s.set("sha256", Value::string(m.state->sha256));
        s.set("bytes", integer(static_cast<std::int64_t>(m.state->bytes)));
        // Since version 17, and only when the state names files, so a
        // session with none is written as version 16 wrote it.
        if (!m.state->files.empty()) {
            Value& fs = s.set("files", Value::array());
            for (const PluginFileRef& f : m.state->files) {
                Value& e = fs.push(Value::object());
                e.set("path", Value::string(f.path));
                e.set("sha256", Value::string(f.sha256));
                e.set("bytes", integer(static_cast<std::int64_t>(f.bytes)));
            }
        }
    }
    return v;
}

// A send's structure and values in one object, as an insert's.
Value send_value(const Send& sd, const SendMix& m) {
    Value v = Value::object();
    v.set("id", id_value(sd.id));
    v.set("slot", integer(sd.slot));
    v.set("bus", id_value(sd.bus));
    v.set("level_db", Value::number_float(m.level_db));
    v.set("pan", Value::number_float(m.pan));
    v.set("follow_pan", Value::boolean(m.follow_pan));
    v.set("mute", Value::boolean(m.mute));
    v.set("pre", Value::boolean(m.pre));
    return v;
}

// A strip's "automation": a plugin lane carries "insert" and "key", a send
// lane "send", any other neither.
Value lanes_value(const AutomationLanes& lanes) {
    Value v = Value::array();
    for (const auto& l : lanes) {
        Value& lv = v.push(Value::object());
        lv.set("param", Value::string(name_of(kAutomationParams, l->param)));
        if (l->param == AutomationParam::Plugin) {
            lv.set("insert", id_value(l->insert));
            lv.set("key", Value::string(l->key));
        }
        if (l->param == AutomationParam::SendLevel || l->param == AutomationParam::SendPan) {
            lv.set("send", id_value(l->send));
        }
        Value& points = lv.set("points", Value::array());
        for (const AutomationPoint& pt : l->points) {
            Value& e = points.push(Value::array());
            e.push(integer(pt.at));
            e.push(Value::number_float(pt.value));
        }
    }
    return v;
}

}  // namespace sonora::model::sfio
