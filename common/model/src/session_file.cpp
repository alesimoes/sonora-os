#include "session_file_internal.h"

namespace sonora::model {

using namespace sfio;

std::string LoadError::text() const {
    std::string s;
    if (line > 0) {
        s = "line " + std::to_string(line) + ", column " + std::to_string(column) + ": ";
    }
    if (!path.empty()) s += path + ": ";
    return s + message;
}

bool file_format_version(std::string_view bytes, std::int64_t& version) {
    Value root;
    json::Error perr;
    if (!json::parse(bytes, root, perr)) return false;
    if (!root.is_object() || root.members().empty() ||
        root.members().front().first != "sonora_session") {
        return false;
    }
    const Value& v = root.members().front().second;
    return v.is_integer_lexeme() && v.to_int64(version);
}

bool file_save_generation(std::string_view bytes, std::uint64_t& generation) {
    Value root;
    json::Error perr;
    if (!json::parse(bytes, root, perr)) return false;
    if (!root.is_object() || root.members().empty() ||
        root.members().front().first != "sonora_session") {
        return false;
    }
    for (const auto& [key, v] : root.members()) {
        if (key != "save_generation") continue;
        std::int64_t n = 0;
        if (!v.is_integer_lexeme() || !v.to_int64(n) || n < 0) return false;
        generation = static_cast<std::uint64_t>(n);
        return true;
    }
    return false;
}

bool serialize(const Snapshot& s, const WriteInfo& info, std::string& out,
               std::string& error, SequenceDigests* digests) {
    SequenceDigests local;
    if (digests == nullptr) digests = &local;
    std::string why;
    if (!check_invariants(s, why)) {
        error = "refusing to write a session that would not load: " + why;
        return false;
    }
    if (info.save_generation > static_cast<std::uint64_t>(kMaxInteger)) {
        error = "save_generation is out of range";
        return false;
    }
    Value root = Value::object();
    root.set("sonora_session", integer(kFormatVersion));
    root.set("written_by", Value::string(info.written_by));
    root.set("save_generation", integer(static_cast<std::int64_t>(info.save_generation)));
    const SessionSettings& st = s.settings;
    root.set("name", Value::string(st.name));
    root.set("sample_rate", integer(st.sample_rate));
    root.set("audio_format", Value::string(name_of(kFormats, st.audio_format)));
    Value& tc = root.set("timecode", Value::object());
    tc.set("origin", integer(st.timecode.origin));
    tc.set("fps", Value::string(name_of(kFps, st.timecode.fps)));
    Value& tempo = root.set("tempo", Value::array());
    for (const TempoEntry& t : st.tempo) {
        Value& e = tempo.push(Value::object());
        e.set("at", integer(t.at));
        e.set("bpm", Value::number_float(t.bpm));
        e.set("meter", pair(t.meter[0], t.meter[1]));
    }
    Value& tr = root.set("transport", Value::object());
    tr.set("loop", pair(st.transport.loop[0], st.transport.loop[1]));
    tr.set("punch", pair(st.transport.punch[0], st.transport.punch[1]));
    tr.set("pre_roll", integer(st.transport.pre_roll));
    tr.set("post_roll", integer(st.transport.post_roll));
    tr.set("punch_crossfade", integer(st.transport.punch_crossfade));
    tr.set("count_off_bars", integer(st.transport.count_off_bars));
    tr.set("loop_playback", Value::boolean(st.transport.loop_playback));
    tr.set("loop_record", Value::boolean(st.transport.loop_record));
    tr.set("input_only", Value::boolean(st.transport.input_only));
    tr.set("rolls_on", Value::boolean(st.transport.rolls_on));
    tr.set("quick_punch", Value::boolean(st.transport.quick_punch));
    Value& bus = root.set("monitor_bus", Value::object());
    bus.set("outputs", pair(s.mix.bus.outputs[0], s.mix.bus.outputs[1]));
    bus.set("gain_db", Value::number_float(s.mix.bus.gain_db));
    bus.set("pan_law_db", Value::number_float(s.mix.bus.pan_law_db));
    bus.set("automation_mode", Value::string(name_of(kAutomationModes, s.mix.bus.automation)));
    bus.set("automation", lanes_value(s.edit->master_automation));
    if (!s.edit->master_inserts.empty()) {
        Value& mins = bus.set("inserts", Value::array());
        for (const Insert& in : s.edit->master_inserts) {
            mins.push(insert_value(in, *s.mix.find_insert(in.id)));
        }
    }

    Value& sources = root.set("sources", Value::array());
    for (const Source& src : s.sources->sources) sources.push(source_value(src));
    Value& midi_sources = root.set("midi_sources", Value::array());
    for (const MidiSource& src : s.sources->midi_sources) {
        midi_sources.push(midi_source_value(src));
    }

    Value& tracks = root.set("tracks", Value::array());
    for (const auto& tp : s.edit->tracks) {
        const TrackEdit& t = *tp;
        const TrackMix& m = *s.mix.find(t.id);   // check_invariants guarantees it
        const bool audio = t.kind == TrackKind::Audio;
        const bool midi = t.kind == TrackKind::Midi;
        Value& tv = tracks.push(Value::object());
        tv.set("id", id_value(t.id));
        tv.set("kind", Value::string(name_of(kTrackKinds, t.kind)));
        tv.set("name", Value::string(t.name));
        tv.set("colour", integer(t.colour));
        if (!midi) tv.set("channels", integer(t.channels));
        if (audio) {
            Value& input = tv.set("input", Value::array());
            for (const std::uint16_t c : m.input) input.push(integer(c));
            if (!m.input_unit.empty()) tv.set("input_unit", Value::string(m.input_unit));
        } else {
            tv.set("midi_input", port_value(m.midi.in_port, m.midi.in_channel));
            if (midi) tv.set("midi_output", port_value(m.midi.out_port, m.midi.out_channel));
        }
        tv.set("monitor", Value::string(name_of(kMonitors, m.monitor)));
        if (!midi) {
            tv.set("gain_db", Value::number_float(m.gain_db));
            tv.set("pan", Value::number_float(m.pan));
        }
        tv.set("mute", Value::boolean(m.mute));
        tv.set("solo", Value::boolean(m.solo));
        tv.set("solo_safe", Value::boolean(m.solo_safe));
        if (audio) tv.set("track_punch", Value::boolean(m.track_punch));
        if (audio && m.record_safe) tv.set("record_safe", Value::boolean(true));
        if (audio && !m.filters.is_default()) {
            tv.set("filters", detail::track_filters_value(m.filters));
        }
        if (audio && !m.input_stage.is_default()) {
            tv.set("input_stage", detail::input_stage_value(m.input_stage));
        }
        tv.set("active_playlist", id_value(t.active_playlist));
        if (!midi) {
            Value& inserts = tv.set("inserts", Value::array());
            for (const Insert& in : t.inserts) {
                // check_invariants guarantees every insert its values.
                inserts.push(insert_value(in, *s.mix.find_insert(in.id)));
            }
            Value& sends = tv.set("sends", Value::array());
            for (const Send& sd : t.sends) sends.push(send_value(sd, *s.mix.find_send(sd.id)));
            tv.set("output", id_value(t.output));
            tv.set("automation_mode", Value::string(name_of(kAutomationModes, m.automation)));
            tv.set("automation", lanes_value(t.automation));
        }
        Value& pls = tv.set("playlists", Value::array());
        for (const auto& mp : t.midi_playlists) {
            Value& pv = pls.push(Value::object());
            pv.set("id", id_value(mp->id));
            pv.set("name", Value::string(mp->name));
            Value& regions = pv.set("regions", Value::array());
            for (const MidiRegion& r : mp->regions) regions.push(midi_region_value(r, *digests));
        }
        for (const auto& pp : t.playlists) {
            Value& pv = pls.push(Value::object());
            pv.set("id", id_value(pp->id));
            pv.set("name", Value::string(pp->name));
            Value& regions = pv.set("regions", Value::array());
            for (const Region& r : pp->regions) regions.push(region_value(r));
            Value& xfades = pv.set("crossfades", Value::array());
            for (const Crossfade& x : pp->crossfades) {
                Value& xv = xfades.push(Value::object());
                xv.set("left", id_value(x.left));
                xv.set("right", id_value(x.right));
                xv.set("length", integer(x.length));
                xv.set("align", Value::string(name_of(kAligns, x.align)));
                xv.set("shape", Value::string(name_of(kShapes, x.shape)));
            }
            if (pp->freeze) {
                Value& fz = pv.set("freeze", Value::object());
                fz.set("from", id_value(pp->freeze->from));
                Value& ins = fz.set("inserts", Value::array());
                for (const Id i : pp->freeze->inserts) ins.push(id_value(i));
            }
        }
    }

    Value& buses = root.set("buses", Value::array());
    for (const Bus& b : s.edit->buses) {
        const BusMix& m = *s.mix.find_bus(b.id);   // check_invariants guarantees it
        Value& bv = buses.push(Value::object());
        bv.set("id", id_value(b.id));
        bv.set("name", Value::string(b.name));
        bv.set("gain_db", Value::number_float(m.gain_db));
        bv.set("pan", Value::number_float(m.pan));
        bv.set("mute", Value::boolean(m.mute));
        bv.set("solo", Value::boolean(m.solo));
        bv.set("automation_mode", Value::string(name_of(kAutomationModes, m.automation)));
        bv.set("output", id_value(b.output));
        detail::write_bus_path(b, bv);
        if (b.colour != kNoBusColour) bv.set("colour", integer(b.colour));
        Value& sends = bv.set("sends", Value::array());
        for (const Send& sd : b.sends) sends.push(send_value(sd, *s.mix.find_send(sd.id)));
        bv.set("automation", lanes_value(b.automation));
        if (!b.inserts.empty()) {
            Value& bins = bv.set("inserts", Value::array());
            for (const Insert& in : b.inserts) {
                bins.push(insert_value(in, *s.mix.find_insert(in.id)));
            }
        }
    }

    if (!s.edit->groups.empty()) {
        Value& groups = root.set("groups", Value::array());
        for (const Group& g : s.edit->groups) {
            Value& gv = groups.push(Value::object());
            gv.set("id", id_value(g.id));
            gv.set("name", Value::string(g.name));
            Value& members = gv.set("members", Value::array());
            for (const Id m : g.members) members.push(id_value(m));
            gv.set("attrs", integer(g.attrs));
            gv.set("relative", Value::boolean(g.relative));
            gv.set("active", Value::boolean(g.active));
        }
    }

    if (!s.edit->vcas.empty()) {
        Value& vcas = root.set("vcas", Value::array());
        for (const Vca& v : s.edit->vcas) {
            const VcaMix* m = s.mix.find_vca(v.id);
            Value& vv = vcas.push(Value::object());
            vv.set("id", id_value(v.id));
            vv.set("name", Value::string(v.name));
            Value& members = vv.set("members", Value::array());
            for (const Id t : v.members) members.push(id_value(t));
            vv.set("gain_db", Value::number_float(m != nullptr ? m->gain_db : 0.0f));
            vv.set("mute", Value::boolean(m != nullptr && m->mute));
        }
    }
    if (!s.edit->folders.empty()) {
        Value& folders = root.set("folders", Value::array());
        for (const Folder& f : s.edit->folders) {
            Value& fv = folders.push(Value::object());
            fv.set("id", id_value(f.id));
            fv.set("name", Value::string(f.name));
            Value& members = fv.set("members", Value::array());
            for (const Id t : f.members) members.push(id_value(t));
        }
    }

    Value& markers = root.set("markers", Value::array());
    for (const Marker& m : s.edit->markers->markers) {
        Value& mv = markers.push(Value::object());
        mv.set("id", id_value(m.id));
        mv.set("position", integer(m.position));
        mv.set("name", Value::string(m.name));
        mv.set("length", integer(m.length));
    }
    root.set("session_id", Value::string(s.settings.session_id));
    Value& left = root.set("left_takes", Value::array());
    for (const std::string& path : s.settings.left_takes) left.push(Value::string(path));
    // Only when set (ADR-0247), so a file has one way to say no key.
    if (s.settings.key.set) root.set("key", Value::string(session_key_text(s.settings.key)));
    // Only when it is not the default (ADR-0355), so an untouched click
    // writes the file a version 32 build wrote, bar the version.
    if (!s.settings.click.is_default()) {
        root.set("click", detail::click_bus_value(s.settings.click));
    }
    return json::write(root, out, error);
}

bool deserialize(std::string_view bytes, Loaded& out, LoadError& error,
                 SequenceSource* sequences) {
    error = LoadError{};
    Value root;
    json::Error perr;
    if (!json::parse(bytes, root, perr)) {
        error.message = perr.message;
        error.line = perr.line;
        error.column = perr.column;
        return false;
    }
    Reader rd(error);
    // The magic. Anything else is not a session file, whatever it holds.
    if (!root.is_object() || root.members().empty() ||
        root.members().front().first != "sonora_session") {
        return rd.fail(root, "",
                       "not a Sonora session: \"sonora_session\" must be the first key");
    }
    const Value& version = root.members().front().second;
    std::int64_t file_version = 0;
    if (!version.is_integer_lexeme()) {
        return rd.fail(version, "sonora_session", "must be an integer format version");
    }
    // An integer past int64 is a version from far in the future (or below
    // zero, one that never existed), not a malformed file.
    const bool fits = version.to_int64(file_version);
    const bool negative = !version.text().empty() && version.text().front() == '-';
    // Checked before anything else is read: a newer file's keys are not
    // ours to judge, and a lenient read would show a session that is not
    // the one on disk.
    if (fits ? file_version > kFormatVersion : !negative) {
        return rd.fail(version, "sonora_session",
                       "this session is format version " + version.text() +
                           ", newer than this program, which reads up to version " +
                           std::to_string(kFormatVersion) +
                           "; open it with a newer Sonora");
    }
    if (!fits || file_version < 1) {
        return rd.fail(version, "sonora_session",
                       "format version " + version.text() +
                           " does not exist; versions start at 1");
    }
    std::string why;
    std::vector<Repair> migrated;
    if (!migrate(root, file_version, migrated, why)) {
        error.message = "migrating from format version " + std::to_string(file_version) +
                        ": " + why;
        return false;
    }
    for (Repair& m : migrated) rd.repaired(std::move(m));
    rd.set_version(file_version);

    if (!rd.keys(root, "",
                 {"sonora_session", "written_by", "save_generation", "name",
                  "sample_rate", "audio_format", "timecode", "tempo", "transport",
                  "monitor_bus", "sources", "midi_sources", "tracks", "buses", "markers",
                  "session_id", "left_takes"},
                 {"groups", "vcas", "folders", "key", "click"})) {
        return false;
    }
    Loaded loaded;
    loaded.file_version = file_version;
    if (!rd.text(root, "", "written_by", loaded.written_by)) return false;
    std::int64_t generation = 0;
    if (!rd.integer(root, "", "save_generation", kMaxInteger, generation)) return false;
    loaded.save_generation = static_cast<std::uint64_t>(generation);

    SessionSettings settings;
    if (!read_settings(rd, root, settings)) return false;
    MixState mix;
    if (!read_bus(rd, root, mix.bus)) return false;
    auto pool = std::make_shared<SourcePool>();
    if (!read_sources(rd, root, *pool)) return false;
    if (!read_midi_sources(rd, root, *pool)) return false;
    auto edit = std::make_shared<EditState>();
    SequenceFiles files(sequences);
    if (!read_tracks(rd, root, *pool, files, *edit, mix)) return false;
    if (!read_buses(rd, root, *edit, mix)) return false;
    if (!read_groups(rd, root, *edit)) return false;
    if (!read_vcas_and_folders(rd, root, *edit, mix)) return false;
    if (!read_master_automation(rd, root, *edit, mix)) return false;
    auto markers = std::make_shared<MarkerList>();
    if (!read_markers(rd, root, *markers)) return false;
    edit->markers = std::move(markers);

    Snapshot& s = loaded.snapshot;
    s.edit = std::move(edit);
    s.sources = std::move(pool);
    s.mix = std::move(mix);
    s.settings = std::move(settings);
    s.revision = 0;
    s.next_id = rd.max_id() + 1;
    loaded.repairs = rd.take_repairs();
    loaded.missing_sequences = files.take_missing();
    loaded.verified_sequences = files.take_verified();
    // Every check above ran with a line; this one is the net under them,
    // the same function apply() answers to.
    if (!check_invariants(s, why)) {
        error.message = why;
        return false;
    }
    // Refused here, by name, rather than opened and then never attachable.
    why = oversized_chunk(*s.edit);
    if (!why.empty()) {
        error.message = why;
        return false;
    }
    out = std::move(loaded);
    return true;
}

}  // namespace sonora::model
