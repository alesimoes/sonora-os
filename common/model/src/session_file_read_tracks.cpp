#include "session_file_internal.h"

namespace sonora::model::sfio {


// Absent: no group. Which tracks it names is check_invariants' to say.
bool read_groups(Reader& rd, const Value& root, EditState& edit) {
    const Value* list = root.find("groups");
    if (list == nullptr) return true;
    if (!list->is_array()) return rd.fail(*list, "groups", "must be an array");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path("groups", i);
        const Value* members = nullptr;
        Group g;
        std::int64_t attrs = 0;
        if (!rd.keys(v, p, {"id", "name", "members", "attrs", "relative", "active"}) ||
            !rd.id(v, p, "id", g.id) || !rd.claim(g.id, v, p) || !rd.text(v, p, "name", g.name) ||
            !rd.array(v, p, "members", members) || !rd.integer(v, p, "attrs", 255, attrs) ||
            !rd.flag(v, p, "relative", g.relative) || !rd.flag(v, p, "active", g.active)) {
            return false;
        }
        g.attrs = static_cast<std::uint8_t>(attrs);
        for (std::size_t k = 0; k < members->items().size(); ++k) {
            const Value& m = members->items()[k];
            std::int64_t n = 0;
            if (!m.is_integer_lexeme() || !m.to_int64(n) || n < 1 || n > kMaxInteger) {
                return rd.fail(m, p + ".members[" + std::to_string(k) + "]",
                               "must be a track id");
            }
            g.members.push_back(static_cast<Id>(n));
        }
        edit.groups.push_back(std::move(g));
    }
    return true;
}

// Absent: none. Which tracks they name is check_invariants' to say.
bool read_member_ids(Reader& rd, const Value& v, const std::string& p, std::vector<Id>& out) {
    const Value* members = nullptr;
    if (!rd.array(v, p, "members", members)) return false;
    for (std::size_t k = 0; k < members->items().size(); ++k) {
        const Value& m = members->items()[k];
        std::int64_t n = 0;
        if (!m.is_integer_lexeme() || !m.to_int64(n) || n < 1 || n > kMaxInteger) {
            return rd.fail(m, p + ".members[" + std::to_string(k) + "]", "must be a track id");
        }
        out.push_back(static_cast<Id>(n));
    }
    return true;
}

bool read_vcas_and_folders(Reader& rd, const Value& root, EditState& edit, MixState& mix) {
    if (const Value* list = root.find("vcas")) {
        if (!list->is_array()) return rd.fail(*list, "vcas", "must be an array");
        for (std::size_t i = 0; i < list->items().size(); ++i) {
            const Value& v = list->items()[i];
            const std::string p = index_path("vcas", i);
            Vca vca;
            VcaMix m;
            if (!rd.keys(v, p, {"id", "name", "members", "gain_db", "mute"}) ||
                !rd.id(v, p, "id", vca.id) || !rd.claim(vca.id, v, p) ||
                !rd.text(v, p, "name", vca.name) || !read_member_ids(rd, v, p, vca.members) ||
                !rd.real(v, p, "gain_db", m.gain_db) || !rd.flag(v, p, "mute", m.mute)) {
                return false;
            }
            std::string where;
            if (!rd.checked(detail::vca_mix_problem(m, where), v, p, where)) return false;
            m.vca = vca.id;
            mix.vcas.push_back(m);
            edit.vcas.push_back(std::move(vca));
        }
    }
    if (const Value* list = root.find("folders")) {
        if (!list->is_array()) return rd.fail(*list, "folders", "must be an array");
        for (std::size_t i = 0; i < list->items().size(); ++i) {
            const Value& v = list->items()[i];
            const std::string p = index_path("folders", i);
            Folder f;
            if (!rd.keys(v, p, {"id", "name", "members"}) || !rd.id(v, p, "id", f.id) ||
                !rd.claim(f.id, v, p) || !rd.text(v, p, "name", f.name) ||
                !read_member_ids(rd, v, p, f.members)) {
                return false;
            }
            edit.folders.push_back(std::move(f));
        }
    }
    return true;
}

bool read_buses(Reader& rd, const Value& root, EditState& edit, MixState& mix) {
    const Value* list = nullptr;
    if (!rd.array(root, "", "buses", list)) return false;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path("buses", i);
        if (!rd.keys(v, p,
                     {"id", "name", "gain_db", "pan", "mute", "solo", "output", "sends",
                      "automation", "automation_mode"},
                     {"hardware", "hardware_width", "implicit", "inserts", "colour"})) {
            return false;
        }
        Bus b;
        BusMix m;
        if (!rd.id(v, p, "id", b.id)) return false;
        if (!rd.claim(b.id, v, p)) return false;
        m.bus = b.id;
        if (!rd.text(v, p, "name", b.name)) return false;
        if (!rd.checked(detail::valid_text(b.name) ? "" : "is not valid UTF-8", v, p + ".name",
                        "")) {
            return false;
        }
        if (!rd.real(v, p, "gain_db", m.gain_db)) return false;
        if (!rd.real(v, p, "pan", m.pan)) return false;
        if (!rd.flag(v, p, "mute", m.mute)) return false;
        if (!rd.flag(v, p, "solo", m.solo)) return false;
        if (!rd.choice(v, p, "automation_mode", kAutomationModes, m.automation)) return false;
        // Whether it names a bus is check_invariants' to say, as a send's.
        if (!rd.id(v, p, "output", b.output)) return false;
        std::string at;
        if (!rd.checked(detail::read_bus_path(v, b, at), v, p, at)) return false;
        if (v.find("colour") != nullptr) {
            std::int64_t colour = 0;
            if (!rd.integer(v, p, "colour", kColours - 1, colour)) return false;
            b.colour = static_cast<std::uint8_t>(colour);
        }
        std::string where;
        const std::string why = detail::bus_mix_problem(m, where);
        if (where == "automation") where = "automation_mode";
        if (!rd.checked(why, v, p, where)) return false;
        if (!read_sends(rd, v, p, b.sends, mix)) return false;
        if (!read_strip_inserts(rd, v, p, b.inserts, mix)) return false;
        if (!read_lanes(rd, v, p, b.automation)) return false;
        migrate_strip_volume(rd, p, b.automation, m.gain_db, false);
        if (!rd.checked(detail::lanes_problem(detail::lane_strip(b), b.automation, where), v, p,
                        where)) {
            return false;
        }
        edit.buses.push_back(std::move(b));
        mix.buses.push_back(m);
    }
    return true;
}

bool read_tracks(Reader& rd, const Value& root, const SourcePool& pool, SequenceFiles& files,
                 EditState& edit, MixState& mix) {
    const Value* list = nullptr;
    if (!rd.array(root, "", "tracks", list)) return false;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path("tracks", i);
        auto t = std::make_shared<TrackEdit>();
        if (!v.is_object()) return rd.fail(v, p, "must be an object");
        if (v.find("kind") == nullptr) return rd.fail(v, p, "missing required key \"kind\"");
        if (!rd.choice(v, p, "kind", kTrackKinds, t->kind)) return false;
        const bool audio = t->kind == TrackKind::Audio;
        const bool midi = t->kind == TrackKind::Midi;
        // The key set is the kind's (midi.md §4.3): a key another kind has
        // is as unknown here as a misspelt one.
        bool keys_ok = false;
        if (audio) {
            keys_ok = rd.keys(v, p,
                              {"id", "kind", "name", "colour", "channels", "input", "monitor",
                               "gain_db", "pan", "mute", "solo", "solo_safe", "track_punch",
                               "active_playlist", "inserts", "sends", "output", "automation",
                               "automation_mode", "playlists"},
                              {"record_safe", "input_unit", "filters", "input_stage"});
        } else if (midi) {
            keys_ok = rd.keys(v, p,
                              {"id", "kind", "name", "colour", "midi_input", "midi_output",
                               "monitor", "mute", "solo", "solo_safe", "active_playlist",
                               "playlists"});
        } else {
            keys_ok = rd.keys(v, p,
                              {"id", "kind", "name", "colour", "channels", "midi_input",
                               "monitor", "gain_db", "pan", "mute", "solo", "solo_safe",
                               "active_playlist", "inserts", "sends", "output", "automation",
                               "automation_mode", "playlists"});
        }
        if (!keys_ok) return false;
        TrackMix m;
        if (!rd.id(v, p, "id", t->id)) return false;
        if (!rd.claim(t->id, v, p)) return false;
        m.track = t->id;
        if (!rd.text(v, p, "name", t->name)) return false;
        if (!rd.checked(detail::valid_text(t->name) ? "" : "is not valid UTF-8", v,
                        p + ".name", "")) {
            return false;
        }
        if (!rd.small(v, p, "colour", t->colour)) return false;
        if (t->colour >= kColours) {
            return rd.fail(*v.find("colour"), p + ".colour", detail::track_colour_problem());
        }
        if (!midi) {
            if (!rd.small(v, p, "channels", t->channels)) return false;
            if (t->channels < 1 || t->channels > 2) {
                return rd.fail(*v.find("channels"), p + ".channels",
                               "must be 1 or 2 in this version");
            }
        } else {
            t->channels = 0;
        }
        if (audio) {
            const Value* input = nullptr;
            if (!rd.array(v, p, "input", input)) return false;
            for (std::size_t c = 0; c < input->items().size(); ++c) {
                const Value& e = input->items()[c];
                std::int64_t n = 0;
                if (!e.is_integer_lexeme() || !e.to_int64(n) || n < 0 || n > 0xFFFF) {
                    return rd.fail(e, index_path(p + ".input", c),
                                   "must be a capture channel index from 0 to 65535");
                }
                m.input.push_back(static_cast<std::uint16_t>(n));
            }
            // Written only when not the master's (ADR-0289), so a file has
            // one way to say "the master".
            if (v.find("input_unit") != nullptr) {
                if (!rd.text(v, p, "input_unit", m.input_unit)) return false;
                if (m.input_unit.empty()) {
                    return rd.fail(*v.find("input_unit"), p + ".input_unit",
                                   "is written only when it names a unit");
                }
            }
        } else {
            if (!read_port(rd, v, p, "midi_input", m.midi.in_port, m.midi.in_channel)) {
                return false;
            }
            if (midi &&
                !read_port(rd, v, p, "midi_output", m.midi.out_port, m.midi.out_channel)) {
                return false;
            }
        }
        if (!rd.choice(v, p, "monitor", kMonitors, m.monitor)) return false;
        if (!midi) {
            if (!rd.real(v, p, "gain_db", m.gain_db)) return false;
            if (!rd.real(v, p, "pan", m.pan)) return false;
        }
        if (!rd.flag(v, p, "mute", m.mute)) return false;
        if (!rd.flag(v, p, "solo", m.solo)) return false;
        if (!rd.flag(v, p, "solo_safe", m.solo_safe)) return false;
        if (audio && !rd.flag(v, p, "track_punch", m.track_punch)) return false;
        // Written only when on (ADR-0245), so a file has one way to say off.
        if (audio && v.find("record_safe") != nullptr) {
            if (!rd.flag(v, p, "record_safe", m.record_safe)) return false;
            if (!m.record_safe) {
                return rd.fail(*v.find("record_safe"), p + ".record_safe",
                               "is written only when the track is record-safe");
            }
        }
        // Written only when not the default (ADR-0371), so a file has one way
        // to say both out.
        if (audio && v.find("filters") != nullptr) {
            const Value& fv = *v.find("filters");
            std::string at;
            const std::string why = detail::read_track_filters(fv, m.filters, at);
            if (!why.empty()) {
                return rd.fail(fv, p + ".filters" + (at.empty() ? "" : "." + at), why);
            }
            if (m.filters.is_default()) {
                return rd.fail(fv, p + ".filters", "is written only when not the default");
            }
        }
        if (const Value* sv = audio ? v.find("input_stage") : nullptr) {   // ADR-0387
            std::string at;
            const std::string why = detail::read_input_stage(*sv, m.input_stage, at);
            if (!why.empty()) {
                return rd.fail(*sv, p + ".input_stage" + (at.empty() ? "" : "." + at), why);
            }
        }
        if (!midi && !rd.choice(v, p, "automation_mode", kAutomationModes, m.automation)) {
            return false;
        }
        std::string where;
        std::string why = detail::mix_problem(m, t->kind, t->channels, where);
        if (where == "automation") where = "automation_mode";
        if (!rd.checked(why, v, p, where)) return false;
        if (!rd.id(v, p, "active_playlist", t->active_playlist)) return false;
        if (!midi && !read_inserts(rd, v, p, *t, mix)) return false;
        if (!midi && !read_sends(rd, v, p, t->sends, mix)) return false;
        if (!midi && !rd.id(v, p, "output", t->output)) return false;
        if (!midi && !read_automation(rd, v, p, *t, m)) return false;
        const Value* pls = nullptr;
        if (!rd.array(v, p, "playlists", pls)) return false;
        if (pls->items().empty()) {
            return rd.fail(*pls, p + ".playlists", "a track needs at least one playlist");
        }
        bool active = false;
        for (std::size_t k = 0; k < pls->items().size(); ++k) {
            const std::string pp = index_path(p + ".playlists", k);
            if (audio) {
                Playlist pl;
                if (!read_playlist(rd, pls->items()[k], pp, pool, t->channels, pl)) return false;
                active = active || pl.id == t->active_playlist;
                t->playlists.push_back(std::make_shared<Playlist>(std::move(pl)));
            } else {
                MidiPlaylist pl;
                if (!read_midi_playlist(rd, pls->items()[k], pp, pool, files, pl)) return false;
                active = active || pl.id == t->active_playlist;
                t->midi_playlists.push_back(std::make_shared<MidiPlaylist>(std::move(pl)));
            }
        }
        if (!active) {
            return rd.fail(*v.find("active_playlist"), p + ".active_playlist",
                           "names no playlist of this track");
        }
        edit.tracks.push_back(std::move(t));
        mix.tracks.push_back(std::move(m));
    }
    return true;
}

bool read_markers(Reader& rd, const Value& root, MarkerList& out) {
    const Value* list = nullptr;
    if (!rd.array(root, "", "markers", list)) return false;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path("markers", i);
        if (!rd.keys(v, p, {"id", "position", "name", "length"})) return false;
        Marker m;
        if (!rd.id(v, p, "id", m.id)) return false;
        if (!rd.frames(v, p, "position", m.position)) return false;
        if (!rd.text(v, p, "name", m.name)) return false;
        if (!rd.frames(v, p, "length", m.length)) return false;
        if (!rd.checked(detail::marker_problem(m), v, p, "")) return false;
        if (!out.markers.empty()) {
            const Marker& prev = out.markers.back();
            if (m.position < prev.position ||
                (m.position == prev.position && m.id < prev.id)) {
                return rd.fail(v, p + ".position", "markers must be sorted by position");
            }
        }
        if (!rd.claim(m.id, v, p)) return false;
        out.markers.push_back(std::move(m));
    }
    return true;
}

}  // namespace sonora::model::sfio
