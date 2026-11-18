// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/session_file.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "checks.h"
#include "midi_json.h"
#include "session_migrations.h"
#include "sonora/json/json.h"
#include "sonora/model/musical_map.h"
#include "sonora/sha256.h"

namespace sonora::model {

namespace {

using json::Value;

// --- enumerations, as the file spells them ---------------------------------

template <typename E>
struct Name {
    const char* text;
    E value;
};

constexpr Name<FadeShape> kShapes[] = {{"linear", FadeShape::Linear},
                                       {"equal_power", FadeShape::EqualPower},
                                       {"s_curve", FadeShape::SCurve}};
constexpr Name<Align> kAligns[] = {
    {"centre", Align::Centre}, {"pre", Align::Pre}, {"post", Align::Post}};
constexpr Name<AudioFormat> kFormats[] = {{"int24", AudioFormat::Int24},
                                          {"float32", AudioFormat::Float32}};
constexpr Name<SourceKind> kKinds[] = {{"recorded", SourceKind::Recorded},
                                       {"imported", SourceKind::Imported}};
constexpr Name<MonitorMode> kMonitors[] = {{"auto", MonitorMode::Auto},
                                           {"input", MonitorMode::Input},
                                           {"off", MonitorMode::Off}};
constexpr Name<Fps> kFps[] = {{"23.976", Fps::F23_976}, {"24", Fps::F24},
                              {"25", Fps::F25},         {"29.97", Fps::F29_97},
                              {"29.97df", Fps::F29_97df}, {"30", Fps::F30}};
constexpr Name<PluginFormat> kPluginFormats[] = {{"lv2", PluginFormat::Lv2},
                                                 {"vst3", PluginFormat::Vst3}};
constexpr Name<TrackKind> kTrackKinds[] = {{"audio", TrackKind::Audio},
                                           {"midi", TrackKind::Midi},
                                           {"instrument", TrackKind::Instrument}};
constexpr Name<AutomationMode> kAutomationModes[] = {
    {"off", AutomationMode::Off},     {"read", AutomationMode::Read},
    {"touch", AutomationMode::Touch}, {"latch", AutomationMode::Latch},
    {"write", AutomationMode::Write}, {"trim", AutomationMode::Trim},
    {"write_trim", AutomationMode::WriteTrim}};
constexpr Name<AutomationParam> kAutomationParams[] = {
    {"volume", AutomationParam::Volume},
    {"pan", AutomationParam::Pan},
    {"plugin", AutomationParam::Plugin},
    {"volume_trim", AutomationParam::VolumeTrim},
    {"mute", AutomationParam::Mute},
    {"send_level", AutomationParam::SendLevel},
    {"send_pan", AutomationParam::SendPan}};

template <typename E, std::size_t N>
const char* name_of(const Name<E> (&table)[N], E v) {
    for (const auto& n : table) {
        if (n.value == v) return n.text;
    }
    return table[0].text;
}

// --- migration --------------------------------------------------------------

// kMigrations[v - 1] turns a version-v tree into version v + 1, in place: a
// pure function on the parsed tree (session-format.md, "Versioning"). Each
// gets a frozen fixture in common/model/tests/fixtures that must load
// forever. What a step had to change rather than fill in, it reports in
// `repairs`, by key path with the old and the new value, for the opener to show.
using Migration = bool (*)(Value& root, std::vector<Repair>& repairs, std::string& error);

// v1 -> v2 (ADR-0012 §6.2): every track gains "inserts": [], nothing else.
// Whatever is not shaped like a track is left for the reader to refuse with
// its own message and line.
bool v1_to_v2(Value& root, std::vector<Repair>&, std::string& error) {
    Value* tracks = root.find("tracks");
    if (tracks == nullptr || !tracks->is_array()) return true;
    for (std::size_t i = 0; i < tracks->items().size(); ++i) {
        Value& t = tracks->items()[i];
        if (!t.is_object()) continue;
        if (t.find("inserts") != nullptr) {
            error = "tracks[" + std::to_string(i) +
                    "] has \"inserts\", which version 1 does not define";
            return false;
        }
        t.set("inserts", Value::array());
    }
    return true;
}

// v2 -> v3: every track gains "solo_safe": false, nothing else.
bool v2_to_v3(Value& root, std::vector<Repair>&, std::string& error) {
    Value* tracks = root.find("tracks");
    if (tracks == nullptr || !tracks->is_array()) return true;
    for (std::size_t i = 0; i < tracks->items().size(); ++i) {
        Value& t = tracks->items()[i];
        if (!t.is_object()) continue;
        if (t.find("solo_safe") != nullptr) {
            error = "tracks[" + std::to_string(i) +
                    "] has \"solo_safe\", which version 2 does not define";
            return false;
        }
        t.set("solo_safe", Value::boolean(false));
    }
    return true;
}

// v3 -> v4 (ADR-0014 §2, midi.md §2.4, owner question O7): the tempo map
// is brought inside the bounds musical time needs. Unlike the steps before
// it this changes values, so each change is reported with the old and the
// new; the version 3 file, which the first save keeps as the pre-migration
// backup, holds the original. A value v3 itself refuses is left for the
// reader to refuse.
bool v3_to_v4(Value& root, std::vector<Repair>& repairs, std::string&) {
    Value* tempo = root.find("tempo");
    if (tempo == nullptr || !tempo->is_array()) return true;
    const std::string kept = "; the original stays in the version 3 file, which the "
                             "first save keeps as a backup";
    for (std::size_t i = 0; i < tempo->items().size(); ++i) {
        Value& e = tempo->items()[i];
        if (!e.is_object()) continue;
        const std::string p = "tempo[" + std::to_string(i) + "]";
        Value* bpm = e.find("bpm");
        float v = 0.0f;
        if (bpm != nullptr && bpm->is_number() && bpm->to_float(v)) {
            const float fitted = bpm_within_bounds(v);
            if (fitted != v) {
                repairs.push_back({p + ".bpm", bpm->text() + " bpm",
                                   std::string(fitted == kMinBpm ? "1" : "1000") + " bpm",
                                   "outside the 1 to 1000 bpm this version counts musical "
                                   "time in" + kept});
                *bpm = Value::number_float(fitted);
            }
        }
        Value* meter = e.find("meter");
        if (meter == nullptr || !meter->is_array() || meter->items().size() != 2) continue;
        Value& beat = meter->items()[1];
        std::int64_t d = 0;
        if (!beat.is_integer_lexeme() || !beat.to_int64(d) || d < 1 || d > 0xFFFF) continue;
        const std::uint32_t fitted = nearest_meter_denominator(static_cast<std::uint32_t>(d));
        if (fitted == static_cast<std::uint32_t>(d)) continue;
        const std::string beats = meter->items()[0].text();
        repairs.push_back({p + ".meter", beats + "/" + beat.text(),
                           beats + "/" + std::to_string(fitted),
                           "the beat is not a power of two from 1 to 64" + kept});
        beat = Value::integer(fitted);
    }
    return true;
}

// v4 -> v5 (ADR-0014 §3): every track is an audio track and gains
// "kind": "audio"; the top level gains "midi_sources": []. Nothing else.
bool v4_to_v5(Value& root, std::vector<Repair>&, std::string& error) {
    if (root.find("midi_sources") != nullptr) {
        error = "the file has \"midi_sources\", which version 4 does not define";
        return false;
    }
    root.set("midi_sources", Value::array());
    Value* tracks = root.find("tracks");
    if (tracks == nullptr || !tracks->is_array()) return true;
    for (std::size_t i = 0; i < tracks->items().size(); ++i) {
        Value& t = tracks->items()[i];
        if (!t.is_object()) continue;
        if (t.find("kind") != nullptr) {
            error = "tracks[" + std::to_string(i) +
                    "] has \"kind\", which version 4 does not define";
            return false;
        }
        t.set("kind", Value::string("audio"));
    }
    return true;
}

// v5 -> v6 (ADR-0015 §3): a MIDI region's three inline lists move under
// "data": {"inline": {...}}, the one shape of "data" only this step makes,
// and the reader takes the sequence from them as version 5 did. No file is
// written here (a migration is a pure function on the tree); the first
// save writes one per sequence and keeps the version 5 file as a backup,
// so this is reported.
bool v5_to_v6(Value& root, std::vector<Repair>& repairs, std::string& error) {
    Value* tracks = root.find("tracks");
    if (tracks == nullptr || !tracks->is_array()) return true;
    std::size_t moved = 0;
    for (std::size_t i = 0; i < tracks->items().size(); ++i) {
        Value& t = tracks->items()[i];
        const Value* kind = t.is_object() ? t.find("kind") : nullptr;
        if (kind == nullptr || !kind->is_string() || kind->text() == "audio") continue;
        Value* pls = t.find("playlists");
        if (pls == nullptr || !pls->is_array()) continue;
        for (std::size_t k = 0; k < pls->items().size(); ++k) {
            Value& pl = pls->items()[k];
            Value* regions = pl.is_object() ? pl.find("regions") : nullptr;
            if (regions == nullptr || !regions->is_array()) continue;
            for (std::size_t r = 0; r < regions->items().size(); ++r) {
                Value& rv = regions->items()[r];
                if (!rv.is_object()) continue;
                if (rv.find("data") != nullptr) {
                    error = "tracks[" + std::to_string(i) + "].playlists[" + std::to_string(k) +
                            "].regions[" + std::to_string(r) +
                            "] has \"data\", which version 5 does not define";
                    return false;
                }
                Value lists = Value::object();
                auto& members = rv.members();
                for (auto it = members.begin(); it != members.end();) {
                    if (it->first == "notes" || it->first == "events" || it->first == "sysex") {
                        lists.set(it->first, std::move(it->second));
                        it = members.erase(it);
                    } else {
                        ++it;
                    }
                }
                Value data = Value::object();
                data.set("inline", std::move(lists));
                rv.set("data", std::move(data));
                ++moved;
            }
        }
    }
    if (moved > 0) {
        repairs.push_back({"MIDI regions", std::to_string(moved) + " with their events inline",
                           "one file per sequence in \"MIDI Sequences/\", written at the next save",
                           "format 6 keeps MIDI beside the session file, which a dense session "
                           "otherwise outgrows; the version 5 file is kept as a backup"});
    }
    return true;
}

// v6 -> v7: the top level gains "session_id": "" and "left_takes": [].
// A session from before has no id until its next save gives it one; its
// older takes have none either, and are told apart by name.
bool v6_to_v7(Value& root, std::vector<Repair>&, std::string& error) {
    for (const char* key : {"session_id", "left_takes"}) {
        if (root.find(key) != nullptr) {
            error = std::string("the file has \"") + key + "\", which version 6 does not define";
            return false;
        }
    }
    root.set("session_id", Value::string(""));
    root.set("left_takes", Value::array());
    return true;
}

// v7 -> v8: the transport gains "count_off_bars": 2 (ADR-0020 §3).
bool v7_to_v8(Value& root, std::vector<Repair>&, std::string& error) {
    Value* tr = root.find("transport");
    if (tr == nullptr || !tr->is_object()) return true;   // the reader names it
    if (tr->find("count_off_bars") != nullptr) {
        error = "the file has \"transport.count_off_bars\", which version 7 does not define";
        return false;
    }
    tr->set("count_off_bars", Value::integer(2));
    return true;
}

// v8 -> v9: the transport gains "loop_playback". A version 8 roll looped
// whenever a loop range was set, so a file with one opens with loop playback
// on and plays as it did; one without opens with it off, a new session's
// default (ADR-0016, update "the loop on switch").
bool v8_to_v9(Value& root, std::vector<Repair>&, std::string& error) {
    Value* tr = root.find("transport");
    if (tr == nullptr || !tr->is_object()) return true;   // the reader names it
    if (tr->find("loop_playback") != nullptr) {
        error = "the file has \"transport.loop_playback\", which version 8 does not define";
        return false;
    }
    // A malformed range is the reader's to name; it opens with loop off.
    bool looped = false;
    std::int64_t a = 0;
    std::int64_t b = 0;
    if (const Value* loop = tr->find("loop");
        loop != nullptr && loop->is_array() && loop->items().size() == 2 &&
        loop->items()[0].to_int64(a) && loop->items()[1].to_int64(b)) {
        looped = a >= 0 && b > a;
    }
    tr->set("loop_playback", Value::boolean(looped));
    return true;
}

// v9 -> v10: the transport gains "loop_record". A version 9 take was a loop
// take exactly when loop playback was on, so loop record opens as loop
// playback was and the next take records as it did (ADR-0016, update "loop
// record as a record mode").
bool v9_to_v10(Value& root, std::vector<Repair>&, std::string& error) {
    Value* tr = root.find("transport");
    if (tr == nullptr || !tr->is_object()) return true;   // the reader names it
    if (tr->find("loop_record") != nullptr) {
        error = "the file has \"transport.loop_record\", which version 9 does not define";
        return false;
    }
    // A loop_playback that is not a bool is the reader's to name.
    const Value* playback = tr->find("loop_playback");
    const bool on = playback != nullptr && playback->is_bool() && playback->as_bool();
    tr->set("loop_record", Value::boolean(on));
    return true;
}

// v10 -> v11 (ADR-0022): the session gains "buses": [], and every track
// with audio "sends": []. A version 10 session had no bus to send to.
bool v10_to_v11(Value& root, std::vector<Repair>&, std::string& error) {
    if (root.find("buses") != nullptr) {
        error = "the file has \"buses\", which version 10 does not define";
        return false;
    }
    Value* tracks = root.find("tracks");
    if (tracks != nullptr && tracks->is_array()) {
        for (std::size_t i = 0; i < tracks->items().size(); ++i) {
            Value& t = tracks->items()[i];
            if (!t.is_object()) continue;
            if (t.find("sends") != nullptr) {
                error = "tracks[" + std::to_string(i) +
                        "] has \"sends\", which version 10 does not define";
                return false;
            }
            const Value* kind = t.find("kind");
            if (kind != nullptr && kind->is_string() && kind->text() == "midi") continue;
            t.set("sends", Value::array());
        }
    }
    root.set("buses", Value::array());
    return true;
}

// v11 -> v12 (ADR-0024): every track with audio and every bus gains
// "output": 0, the Master, where a version 11 session played them; every
// bus "solo": false.
bool v11_to_v12(Value& root, std::vector<Repair>&, std::string& error) {
    const auto add = [&](const char* list_key, bool buses) {
        Value* list = root.find(list_key);
        for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
            Value& v = list->items()[i];
            if (!v.is_object()) continue;
            for (const char* key : {"output", "solo"}) {
                if (!buses && std::string(key) == "solo") continue;
                if (v.find(key) != nullptr) {
                    error = std::string(list_key) + "[" + std::to_string(i) + "] has \"" + key +
                            "\", which version 11 does not define";
                    return false;
                }
            }
            const Value* kind = v.find("kind");
            if (!buses && kind != nullptr && kind->is_string() && kind->text() == "midi") continue;
            v.set("output", Value::integer(0));
            if (buses) v.set("solo", Value::boolean(false));
        }
        return true;
    };
    return add("tracks", false) && add("buses", true);
}

// v12 -> v13 (ADR-0027): every track with audio gains "automation": [] and
// "automation_mode": "read", which plays what a version 12 session played.
bool v12_to_v13(Value& root, std::vector<Repair>&, std::string& error) {
    Value* list = root.find("tracks");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        Value& v = list->items()[i];
        if (!v.is_object()) continue;
        for (const char* key : {"automation", "automation_mode"}) {
            if (v.find(key) != nullptr) {
                error = "tracks[" + std::to_string(i) + "] has \"" + key +
                        "\", which version 12 does not define";
                return false;
            }
        }
        const Value* kind = v.find("kind");
        if (kind != nullptr && kind->is_string() && kind->text() == "midi") continue;
        v.set("automation", Value::array());
        v.set("automation_mode", Value::string("read"));
    }
    return true;
}

// v13 -> v14 (ADR-0027 §5, update of 2026-11-01): a lane may be a plugin
// lane, with "insert" and "key". Nothing to fill; a version 13 file that
// already holds one is refused, as it would be by a version 13 reader.
bool v13_to_v14(Value& root, std::vector<Repair>&, std::string& error) {
    Value* list = root.find("tracks");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& t = list->items()[i];
        const Value* lanes = t.is_object() ? t.find("automation") : nullptr;
        if (lanes == nullptr || !lanes->is_array()) continue;
        for (std::size_t k = 0; k < lanes->items().size(); ++k) {
            const Value& l = lanes->items()[k];
            if (!l.is_object()) continue;
            const Value* param = l.find("param");
            const bool plugin = param != nullptr && param->is_string() && param->text() == "plugin";
            if (plugin || l.find("insert") != nullptr || l.find("key") != nullptr) {
                error = "tracks[" + std::to_string(i) + "].automation[" + std::to_string(k) +
                        "] is a plugin lane, which version 13 does not define";
                return false;
            }
        }
    }
    return true;
}

// v14 -> v15 (ADR-0023, update of 2026-11-02): every track gains "colour",
// the one the window gave it by its display position, so a version 14
// session opens looking as it did. Its regions wear their track's, which is
// what a region without the key means.
bool v14_to_v15(Value& root, std::vector<Repair>&, std::string& error) {
    Value* list = root.find("tracks");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        Value& t = list->items()[i];
        if (!t.is_object()) continue;
        if (t.find("colour") != nullptr) {
            error = "tracks[" + std::to_string(i) +
                    "] has \"colour\", which version 14 does not define";
            return false;
        }
        const Value* pls = t.find("playlists");
        if (pls != nullptr && pls->is_array()) {
            for (const Value& pl : pls->items()) {
                const Value* rs = pl.is_object() ? pl.find("regions") : nullptr;
                if (rs == nullptr || !rs->is_array()) continue;
                for (const Value& r : rs->items()) {
                    if (r.is_object() && r.find("colour") != nullptr) {
                        error = "tracks[" + std::to_string(i) +
                                "] has a region with \"colour\", which version 14 does not "
                                "define";
                        return false;
                    }
                }
            }
        }
        t.set("colour", Value::integer(auto_colour(i)));
    }
    return true;
}

// v15 -> v16 (ADR-0027 §8 slice 5): nothing changes. A file that already
// holds a trim lane or the write_trim mode is refused, as a version 15
// reader would refuse it.
bool v15_to_v16(Value& root, std::vector<Repair>&, std::string& error) {
    const Value* list = root.find("tracks");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& t = list->items()[i];
        if (!t.is_object()) continue;
        const std::string path = "tracks[" + std::to_string(i) + "]";
        const Value* mode = t.find("automation_mode");
        if (mode != nullptr && mode->is_string() && mode->text() == "write_trim") {
            error = path + " is in write_trim, which version 15 does not define";
            return false;
        }
        const Value* lanes = t.find("automation");
        if (lanes == nullptr || !lanes->is_array()) continue;
        for (std::size_t k = 0; k < lanes->items().size(); ++k) {
            const Value& l = lanes->items()[k];
            const Value* param = l.is_object() ? l.find("param") : nullptr;
            if (param != nullptr && param->is_string() && param->text() == "volume_trim") {
                error = path + ".automation[" + std::to_string(k) +
                        "] is a volume_trim lane, which version 15 does not define";
                return false;
            }
        }
    }
    return true;
}

// v16 -> v17 (ADR-0029 slice 2): nothing changes; a version 16 state names
// no file. One that already does is refused, as a version 16 reader would.
bool v16_to_v17(Value& root, std::vector<Repair>&, std::string& error) {
    const Value* list = root.find("tracks");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& t = list->items()[i];
        const Value* ins = t.is_object() ? t.find("inserts") : nullptr;
        if (ins == nullptr || !ins->is_array()) continue;
        for (std::size_t k = 0; k < ins->items().size(); ++k) {
            const Value& in = ins->items()[k];
            const Value* st = in.is_object() ? in.find("state") : nullptr;
            if (st != nullptr && st->is_object() && st->find("files") != nullptr) {
                error = "tracks[" + std::to_string(i) + "].inserts[" + std::to_string(k) +
                        "].state names plugin files, which version 16 does not define";
                return false;
            }
        }
    }
    return true;
}

// v17 -> v18 (ADR-0027 §9): every aux bus and the monitor bus gain
// "automation": [], after their last key. A version 17 file that already
// holds either, or a mute or send lane on a track, is refused, as a
// version 17 reader would refuse it.
bool v17_to_v18(Value& root, std::vector<Repair>&, std::string& error) {
    const Value* tracks = root.find("tracks");
    if (tracks != nullptr && tracks->is_array()) {
        for (std::size_t i = 0; i < tracks->items().size(); ++i) {
            const Value& t = tracks->items()[i];
            const Value* lanes = t.is_object() ? t.find("automation") : nullptr;
            if (lanes == nullptr || !lanes->is_array()) continue;
            for (std::size_t k = 0; k < lanes->items().size(); ++k) {
                const Value& l = lanes->items()[k];
                if (!l.is_object()) continue;
                const Value* param = l.find("param");
                const std::string name =
                    param != nullptr && param->is_string() ? param->text() : "";
                if (name == "mute" || name == "send_level" || name == "send_pan" ||
                    l.find("send") != nullptr) {
                    error = "tracks[" + std::to_string(i) + "].automation[" + std::to_string(k) +
                            "] is a mute or send lane, which version 17 does not define";
                    return false;
                }
            }
        }
    }
    Value* buses = root.find("buses");
    if (buses != nullptr && buses->is_array()) {
        for (std::size_t i = 0; i < buses->items().size(); ++i) {
            Value& b = buses->items()[i];
            if (!b.is_object()) continue;
            if (b.find("automation") != nullptr) {
                error = "buses[" + std::to_string(i) +
                        "] has \"automation\", which version 17 does not define";
                return false;
            }
            b.set("automation", Value::array());
        }
    }
    Value* master = root.find("monitor_bus");
    if (master != nullptr && master->is_object()) {
        if (master->find("automation") != nullptr) {
            error = "monitor_bus has \"automation\", which version 17 does not define";
            return false;
        }
        master->set("automation", Value::array());
    }
    return true;
}

// v18 -> v19 (ADR-0041 groups, ADR-0042 clip gain, ADR-0043 record modes): a
// version 18 file that holds
// "groups", or a region with "gain_line", is refused, as a version 18 reader
// would refuse it; one without them opens unchanged. The transport gains
// "input_only" (off, Auto Input), "rolls_on" (on) and "quick_punch" (off), and
// every audio track "track_punch" (on), so an older session records and
// monitors as it did.
bool v18_to_v19(Value& root, std::vector<Repair>&, std::string& error) {
    if (root.find("groups") != nullptr) {
        error = "the file has \"groups\", which version 18 does not define";
        return false;
    }
    const Value* list = root.find("tracks");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& t = list->items()[i];
        const Value* pls = t.is_object() ? t.find("playlists") : nullptr;
        if (pls == nullptr || !pls->is_array()) continue;
        for (const Value& pl : pls->items()) {
            const Value* rs = pl.is_object() ? pl.find("regions") : nullptr;
            if (rs == nullptr || !rs->is_array()) continue;
            for (const Value& r : rs->items()) {
                if (r.is_object() && r.find("gain_line") != nullptr) {
                    error = "tracks[" + std::to_string(i) +
                            "] has a region with \"gain_line\", which version 18 does not "
                            "define";
                    return false;
                }
            }
        }
    }
    Value* tr = root.find("transport");
    if (tr != nullptr && tr->is_object()) {
        for (const char* key : {"input_only", "rolls_on", "quick_punch"}) {
            if (tr->find(key) != nullptr) {
                error = std::string("the file has \"transport.") + key +
                        "\", which version 18 does not define";
                return false;
            }
        }
        tr->set("input_only", Value::boolean(false));
        tr->set("rolls_on", Value::boolean(true));
        tr->set("quick_punch", Value::boolean(false));
    }
    Value* tracks = root.find("tracks");
    if (tracks != nullptr && tracks->is_array()) {
        for (std::size_t i = 0; i < tracks->items().size(); ++i) {
            Value& t = tracks->items()[i];
            if (!t.is_object()) continue;
            const Value* kind = t.find("kind");
            if (kind == nullptr || !kind->is_string() || kind->text() != "audio") continue;
            if (t.find("track_punch") != nullptr) {
                error = "tracks[" + std::to_string(i) +
                        "] has \"track_punch\", which version 18 does not define";
                return false;
            }
            t.set("track_punch", Value::boolean(true));
        }
    }
    return true;
}

// v19 -> v24 (ADR-0052 clip groups and loops): versions 20 to 23 are other
// work's, reserved by the coordinator; each of those lands its own step in
// place of `carried`. A file that holds "clip_group" or "loop" on a region is
// refused, as a reader of the version before would refuse it; one without
// them opens unchanged.
bool carried(Value&, std::vector<Repair>&, std::string&) { return true; }

bool v23_to_v24(Value& root, std::vector<Repair>&, std::string& error) {
    const Value* list = root.find("tracks");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& t = list->items()[i];
        const Value* pls = t.is_object() ? t.find("playlists") : nullptr;
        if (pls == nullptr || !pls->is_array()) continue;
        for (const Value& pl : pls->items()) {
            const Value* rs = pl.is_object() ? pl.find("regions") : nullptr;
            if (rs == nullptr || !rs->is_array()) continue;
            for (const Value& r : rs->items()) {
                for (const char* key : {"clip_group", "loop"}) {
                    if (r.is_object() && r.find(key) != nullptr) {
                        error = "tracks[" + std::to_string(i) + "] has a region with \"" + key +
                                "\", which version 23 does not define";
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

// v19 -> v20 (ADR-0048): the session may hold "vcas" and "folders". A version
// 19 file that holds either key is refused, as a version 19 reader would
// refuse it; one without them opens unchanged.
bool v19_to_v20(Value& root, std::vector<Repair>&, std::string& error) {
    for (const char* key : {"vcas", "folders"}) {
        if (root.find(key) != nullptr) {
            error = std::string("the file has \"") + key + "\", which version 19 does not define";
            return false;
        }
    }
    return true;
}

// v22 -> v23 (ADR-0051): a playlist may carry "freeze", the record of Track
// Freeze. Nothing is added; the reader refuses the key in an older file.
bool v22_to_v23(Value&, std::vector<Repair>&, std::string&) { return true; }

// v24 -> v25 (ADR-0060): an aux bus may carry "hardware". A version 24 file
// that holds it on a bus is refused, as a version 24 reader would refuse it.
bool v24_to_v25(Value& root, std::vector<Repair>&, std::string& error) {
    const Value* list = root.find("buses");
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& b = list->items()[i];
        if (b.is_object() && b.find("hardware") != nullptr) {
            error = "buses[" + std::to_string(i) + "] has \"hardware\", which version 24 does not define";
            return false;
        }
    }
    return true;
}

// v25 -> v26 (ADR-0058): an insert may carry "key_bus", the aux bus keying
// its side-chain input. A version 25 file opens with every insert unkeyed,
// and one that holds the key is refused, as a version 25 reader would.
bool v25_to_v26(Value& root, std::vector<Repair>&, std::string& error) {
    const Value* tracks = root.find("tracks");
    for (std::size_t t = 0; tracks != nullptr && tracks->is_array() && t < tracks->items().size(); ++t) {
        const Value& tv = tracks->items()[t];
        const Value* list = tv.is_object() ? tv.find("inserts") : nullptr;
        for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
            const Value& in = list->items()[i];
            if (in.is_object() && in.find("key_bus") != nullptr) {
                error = "tracks[" + std::to_string(t) + "].inserts[" + std::to_string(i) +
                        "] has \"key_bus\", which version 25 does not define";
                return false;
            }
        }
    }
    return true;
}

// v26 -> v27 (ADR-0244): an aux bus and the monitor bus may carry
// "inserts". A version 26 file opens with none, and one that holds them is
// refused, as a version 26 reader would.
bool v26_to_v27(Value& root, std::vector<Repair>&, std::string& error) {
    const Value* buses = root.find("buses");
    for (std::size_t b = 0; buses != nullptr && buses->is_array() && b < buses->items().size(); ++b) {
        const Value& bv = buses->items()[b];
        if (bv.is_object() && bv.find("inserts") != nullptr) {
            error = "buses[" + std::to_string(b) + "] has \"inserts\", which version 26 does not define";
            return false;
        }
    }
    const Value* master = root.find("monitor_bus");
    if (master != nullptr && master->is_object() && master->find("inserts") != nullptr) {
        error = "monitor_bus has \"inserts\", which version 26 does not define";
        return false;
    }
    return true;
}

const std::array<Migration, kFormatVersion - 1> kMigrations{
    {v1_to_v2, v2_to_v3, v3_to_v4, v4_to_v5, v5_to_v6, v6_to_v7, v7_to_v8, v8_to_v9,
     v9_to_v10, v10_to_v11, v11_to_v12, v12_to_v13, v13_to_v14, v14_to_v15, v15_to_v16,
     v16_to_v17, v17_to_v18, v18_to_v19, v19_to_v20, carried, carried, v22_to_v23, v23_to_v24, v24_to_v25,
     v25_to_v26, v26_to_v27, detail::v27_to_v28, detail::v28_to_v29,
     detail::v29_to_v30, detail::v30_to_v31, detail::v31_to_v32}};

bool migrate(Value& root, std::int64_t from, std::vector<Repair>& repairs,
             std::string& error) {
    for (std::int64_t v = from; v < kFormatVersion; ++v) {
        if (!kMigrations[static_cast<std::size_t>(v - 1)](root, repairs, error)) return false;
    }
    return true;
}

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

class Reader {
public:
    explicit Reader(LoadError& error) : error_(error) {}

    // The file's own version, before migration: where a key's meaning
    // changed between versions, the reader asks it.
    std::int64_t version() const { return version_; }
    void set_version(std::int64_t v) { version_ = v; }

    bool fail(const Value& at, const std::string& path, const std::string& msg) {
        error_.message = msg;
        error_.path = path;
        error_.line = at.line();
        error_.column = at.column();
        return false;
    }

    // The set of keys is strict; their order is not (session-format.md).
    bool keys(const Value& v, const std::string& path,
              std::initializer_list<const char*> required,
              std::initializer_list<const char*> optional = {}) {
        if (!v.is_object()) return fail(v, path, "must be an object");
        for (const auto& kv : v.members()) {
            bool known = false;
            for (const char* k : required) known = known || kv.first == k;
            for (const char* k : optional) known = known || kv.first == k;
            if (!known) {
                return fail(kv.second, key_path(path, kv.first.c_str()),
                            "unknown key \"" + kv.first + "\"");
            }
        }
        for (const char* k : required) {
            if (v.find(k) == nullptr) {
                return fail(v, path, std::string("missing required key \"") + k + "\"");
            }
        }
        return true;
    }

    // Integers: no fraction, no exponent, never through a double, and inside
    // 0 .. 2^53 - 1 unless the field is narrower.
    bool integer(const Value& obj, const std::string& path, const char* key,
                 std::int64_t max, std::int64_t& out) {
        const Value& v = *obj.find(key);
        const std::string p = key_path(path, key);
        std::int64_t n = 0;
        if (!v.is_number()) return fail(v, p, "must be an integer");
        if (!v.is_integer_lexeme()) {
            return fail(v, p, "must be an integer, without a fraction or an exponent");
        }
        if (!v.to_int64(n) || n < 0 || n > max) {
            return fail(v, p, "must be an integer from 0 to " + std::to_string(max));
        }
        out = n;
        return true;
    }

    template <typename T>
    bool small(const Value& obj, const std::string& path, const char* key, T& out) {
        std::int64_t n = 0;
        constexpr auto max = static_cast<std::int64_t>(std::numeric_limits<T>::max());
        if (!integer(obj, path, key, std::min(max, kMaxInteger), n)) return false;
        out = static_cast<T>(n);
        return true;
    }

    bool id(const Value& obj, const std::string& path, const char* key, Id& out) {
        std::int64_t n = 0;
        if (!integer(obj, path, key, kMaxInteger, n)) return false;
        out = static_cast<Id>(n);
        return true;
    }

    bool frames(const Value& obj, const std::string& path, const char* key, Frames& out) {
        return integer(obj, path, key, kMaxInteger, out);
    }

    // Straight into float with from_chars: no double in between, no locale.
    bool real(const Value& obj, const std::string& path, const char* key, float& out) {
        const Value& v = *obj.find(key);
        const std::string p = key_path(path, key);
        if (!v.is_number()) return fail(v, p, "must be a number");
        if (!v.to_float(out)) return fail(v, p, "is too large for a float");
        return true;
    }

    bool text(const Value& obj, const std::string& path, const char* key,
              std::string& out) {
        const Value& v = *obj.find(key);
        if (!v.is_string()) return fail(v, key_path(path, key), "must be a string");
        out = v.text();
        return true;
    }

    bool flag(const Value& obj, const std::string& path, const char* key, bool& out) {
        const Value& v = *obj.find(key);
        if (!v.is_bool()) return fail(v, key_path(path, key), "must be true or false");
        out = v.as_bool();
        return true;
    }

    template <typename E, std::size_t N>
    bool choice(const Value& obj, const std::string& path, const char* key,
                const Name<E> (&table)[N], E& out) {
        const Value& v = *obj.find(key);
        std::string all;
        for (const auto& n : table) {
            if (v.is_string() && v.text() == n.text) {
                out = n.value;
                return true;
            }
            all += (all.empty() ? "\"" : ", \"") + std::string(n.text) + "\"";
        }
        return fail(v, key_path(path, key), "must be one of " + all);
    }

    bool array(const Value& obj, const std::string& path, const char* key,
               const Value*& out) {
        const Value& v = *obj.find(key);
        if (!v.is_array()) return fail(v, key_path(path, key), "must be an array");
        out = &v;
        return true;
    }

    bool range(const Value& obj, const std::string& path, const char* key,
               std::array<Frames, 2>& out) {
        const Value& v = *obj.find(key);
        const std::string p = key_path(path, key);
        if (!v.is_array() || v.items().size() != 2) {
            return fail(v, p, "must be [start, end]");
        }
        for (std::size_t i = 0; i < 2; ++i) {
            const Value& e = v.items()[i];
            std::int64_t n = 0;
            if (!e.is_integer_lexeme() || !e.to_int64(n) || n < 0 || n > kMaxInteger) {
                return fail(e, index_path(p, i),
                            "must be an integer from 0 to " + std::to_string(kMaxInteger));
            }
            out[i] = n;
        }
        return true;
    }

    // Ids share one space across sources, tracks, playlists, regions and
    // markers (session-format.md, "Ids").
    bool claim(Id id, const Value& at, const std::string& path) {
        if (id == 0) return fail(at, path + ".id", "must be at least 1");
        const auto r = ids_.emplace(id, path);
        if (!r.second) {
            return fail(at, path + ".id",
                        "id " + std::to_string(id) + " is already used by " + r.first->second);
        }
        max_id_ = std::max(max_id_, id);
        return true;
    }

    bool checked(const std::string& why, const Value& base, const std::string& path,
                 const std::string& where) {
        if (why.empty()) return true;
        const Value* at = where.empty() ? &base : node_at(&base, where);
        return fail(at != nullptr ? *at : base,
                    where.empty() ? path : (path.empty() ? where : path + "." + where), why);
    }

    Id max_id() const { return max_id_; }

    void repaired(Repair what) { repairs_.push_back(std::move(what)); }
    std::vector<Repair> take_repairs() { return std::move(repairs_); }

private:
    LoadError& error_;
    std::int64_t version_ = 0;
    std::unordered_map<Id, std::string> ids_;
    Id max_id_ = 0;
    std::vector<Repair> repairs_;
};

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
    std::string where;
    return rd.checked(detail::settings_problem(s, where), root, "", where);
}

// The Master's lanes, "automation", are read_master_automation's.
bool read_bus(Reader& rd, const Value& root, MonitorBus& b) {
    const Value& v = *root.find("monitor_bus");
    const std::string p = "monitor_bus";
    // Its "inserts" are read_master_automation's, beside its lanes.
    if (!rd.keys(v, p, {"outputs", "gain_db", "pan_law_db", "automation"}, {"inserts"})) {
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
    std::string where;
    return rd.checked(detail::bus_problem(b, where), v, p, where);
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

template <typename T>
bool read_rows(Reader& rd, const Value& region, const std::string& path, const char* key,
               bool (*read)(const Value&, std::vector<T>&, detail::RowError&),
               std::vector<T>& out) {
    detail::RowError e;
    if (read(*region.find(key), out, e)) return true;
    return rd.fail(*e.at, key_path(path, key) + e.where, e.message);
}

// The sequence files a session names, each read and verified once however
// many regions share it (ADR-0015 §3), and the ones that did not verify
// (O2).
class SequenceFiles {
public:
    explicit SequenceFiles(SequenceSource* source) : source_(source) {}

    std::shared_ptr<const MidiSequence> resolve(const SequenceFileRef& ref,
                                                const std::string& region, Id source) {
        auto it = std::find_if(seen_.begin(), seen_.end(),
                               [&](const Seen& s) { return s.ref == ref; });
        if (it == seen_.end()) {
            Seen s{ref, nullptr, kNone};
            std::string why;
            std::shared_ptr<const MidiSequence> seq = read(ref, why);
            if (seq) {
                verified_.insert(ref.sha256);
            } else {
                auto gone = std::make_shared<MidiSequence>();
                gone->missing = ref;
                seq = std::move(gone);
                s.missing = missing_.size();
                missing_.push_back(MissingSequence{ref, why, {}, {}});
            }
            s.seq = std::move(seq);
            seen_.push_back(std::move(s));
            it = seen_.end() - 1;
        }
        if (it->missing != kNone) {
            MissingSequence& m = missing_[it->missing];
            m.regions.push_back(region);
            if (source != 0 && std::find(m.sources.begin(), m.sources.end(), source) ==
                                   m.sources.end()) {
                m.sources.push_back(source);
            }
        }
        return it->seq;
    }

    std::vector<MissingSequence> take_missing() { return std::move(missing_); }
    std::set<std::string> take_verified() { return std::move(verified_); }

private:
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    struct Seen {
        SequenceFileRef ref;
        std::shared_ptr<const MidiSequence> seq;
        std::size_t missing;
    };

    // Null, with `why`, when the file is not there or does not verify.
    std::shared_ptr<const MidiSequence> read(const SequenceFileRef& ref, std::string& why) {
        if (source_ == nullptr) {
            why = "the session was opened without its folder";
            return nullptr;
        }
        std::uint64_t size = 0;
        std::shared_ptr<const MidiSequence> seq = source_->decoded(ref.sha256, size);
        if (!seq) {
            std::string bytes;
            if (!source_->read(ref.file, bytes, why)) return nullptr;
            size = bytes.size();
            if (size == ref.bytes) {
                if (sha256_hex(bytes) != ref.sha256) {
                    why = "its checksum does not match its name";
                    return nullptr;
                }
                auto decoded = std::make_shared<MidiSequence>();
                std::string error;
                if (!decode_sequence(bytes, *decoded, error)) {
                    why = "it does not decode: " + error;
                    return nullptr;
                }
                seq = std::move(decoded);
            }
        }
        if (size != ref.bytes) {
            why = "it is " + std::to_string(size) + " bytes and the session says " +
                  std::to_string(ref.bytes);
            return nullptr;
        }
        if (seq->note_count() != ref.notes || seq->event_count() != ref.events ||
            seq->sysex_count() != ref.sysex) {
            why = "it holds " + std::to_string(seq->note_count()) + " notes, " +
                  std::to_string(seq->event_count()) + " events and " +
                  std::to_string(seq->sysex_count()) + " SysEx messages, and the session says " +
                  std::to_string(ref.notes) + ", " + std::to_string(ref.events) + " and " +
                  std::to_string(ref.sysex);
            return nullptr;
        }
        return seq;
    }

    SequenceSource* source_;
    // Linear: a session names few distinct sequences beside its regions'
    // events, and a file is read once whatever this costs.
    std::vector<Seen> seen_;
    std::vector<MissingSequence> missing_;
    std::set<std::string> verified_;
};

// A version 5 region's lists, which v5_to_v6 moved under "data.inline".
// Errors keep version 5's key paths, which are the file's.
bool read_inline_sequence(Reader& rd, const Value& data, const std::string& p, MidiRegion& r) {
    if (!rd.keys(data, p + ".data", {"inline"})) return false;
    const Value& lists = *data.find("inline");
    if (!rd.keys(lists, p, {"notes", "events", "sysex"})) return false;
    MidiLists seq;
    if (!read_rows(rd, lists, p, "notes", detail::read_note_rows, seq.notes)) return false;
    if (!read_rows(rd, lists, p, "events", detail::read_event_rows, seq.events)) return false;
    if (!read_rows(rd, lists, p, "sysex", detail::read_sysex_rows, seq.sysex)) return false;
    std::string where;
    if (!rd.checked(detail::sequence_problem(seq, where), lists, p, where)) return false;
    r.data = std::make_shared<const MidiSequence>(std::move(seq));
    return true;
}

bool read_sequence_ref(Reader& rd, const Value& data, const std::string& p, SequenceFiles& files,
                       MidiRegion& r) {
    const std::string dp = p + ".data";
    if (!rd.keys(data, dp, {"file", "sha256", "bytes", "notes", "events", "sysex"})) return false;
    SequenceFileRef ref;
    std::int64_t bytes = 0, notes = 0, events = 0, sysex = 0;
    if (!rd.text(data, dp, "file", ref.file) || !rd.text(data, dp, "sha256", ref.sha256) ||
        !rd.integer(data, dp, "bytes", kMaxInteger, bytes) ||
        !rd.integer(data, dp, "notes", kMaxInteger, notes) ||
        !rd.integer(data, dp, "events", kMaxInteger, events) ||
        !rd.integer(data, dp, "sysex", kMaxInteger, sysex)) {
        return false;
    }
    ref.bytes = static_cast<std::uint64_t>(bytes);
    ref.notes = static_cast<std::uint64_t>(notes);
    ref.events = static_cast<std::uint64_t>(events);
    ref.sysex = static_cast<std::uint64_t>(sysex);
    if (!rd.checked(detail::sequence_ref_problem(ref), data, dp, "")) return false;
    r.data = files.resolve(ref, p, r.source);
    return true;
}

// Absent, the region wears its track's colour; present, it is one of the
// palette's, so "the track's" has one spelling.
bool read_region_colour(Reader& rd, const Value& v, const std::string& p, std::uint8_t& out) {
    out = kTrackColour;
    const Value* c = v.find("colour");
    if (c == nullptr) return true;
    std::uint8_t n = 0;
    if (!rd.small(v, p, "colour", n)) return false;
    if (n >= kColours) {
        return rd.fail(*c, p + ".colour",
                       detail::track_colour_problem() + "; leave it out for the track's");
    }
    out = n;
    return true;
}

bool read_midi_region(Reader& rd, const Value& v, const std::string& p, const SourcePool& pool,
                      SequenceFiles& files, MidiRegion& r) {
    if (!rd.keys(v, p,
                 {"id", "name", "position_ticks", "length_ticks", "offset_ticks", "mute", "data"},
                 {"colour", "source"})) {
        return false;
    }
    if (!rd.id(v, p, "id", r.id)) return false;
    if (!rd.text(v, p, "name", r.name)) return false;
    if (!read_region_colour(rd, v, p, r.colour)) return false;
    if (!rd.frames(v, p, "position_ticks", r.position)) return false;
    if (!rd.frames(v, p, "length_ticks", r.length)) return false;
    if (!rd.frames(v, p, "offset_ticks", r.offset)) return false;
    if (!rd.flag(v, p, "mute", r.mute)) return false;
    if (const Value* src = v.find("source")) {
        if (!rd.id(v, p, "source", r.source)) return false;
        // One spelling for "none", so the writer stays canonical.
        if (r.source == 0) {
            return rd.fail(*src, p + ".source", "must be at least 1; leave it out for none");
        }
    }
    const Value& data = *v.find("data");
    if (!data.is_object()) return rd.fail(data, p + ".data", "must be an object");
    const bool ok = rd.version() < 6 ? read_inline_sequence(rd, data, p, r)
                                     : read_sequence_ref(rd, data, p, files, r);
    if (!ok) return false;
    return rd.checked(detail::midi_region_problem(r, pool), v, p, "");
}

bool read_midi_playlist(Reader& rd, const Value& v, const std::string& p, const SourcePool& pool,
                        SequenceFiles& files, MidiPlaylist& pl) {
    if (!rd.keys(v, p, {"id", "name", "regions"})) return false;
    if (!rd.id(v, p, "id", pl.id)) return false;
    if (!rd.text(v, p, "name", pl.name)) return false;
    if (!rd.claim(pl.id, v, p)) return false;
    const Value* regions = nullptr;
    if (!rd.array(v, p, "regions", regions)) return false;
    for (std::size_t i = 0; i < regions->items().size(); ++i) {
        const Value& rv = regions->items()[i];
        const std::string rp = index_path(p + ".regions", i);
        MidiRegion r;
        if (!read_midi_region(rd, rv, rp, pool, files, r)) return false;
        if (!rd.claim(r.id, rv, rp)) return false;
        pl.regions.push_back(std::move(r));
    }
    // Each region's sequence was checked as it was read.
    std::string where;
    return rd.checked(detail::midi_playlist_problem(pl, pool, false, where), v, p, where);
}

bool read_port(Reader& rd, const Value& track, const std::string& path, const char* key,
               std::string& port, std::uint8_t& channel) {
    const Value& v = *track.find(key);
    const std::string p = key_path(path, key);
    return rd.keys(v, p, {"port", "channel"}) && rd.text(v, p, "port", port) &&
           rd.small(v, p, "channel", channel);
}

bool read_fade(Reader& rd, const Value& region, const std::string& path, const char* key,
               Fade& f) {
    const Value& v = *region.find(key);
    const std::string p = key_path(path, key);
    if (!rd.keys(v, p, {"length", "shape"})) return false;
    if (!rd.frames(v, p, "length", f.length)) return false;
    return rd.choice(v, p, "shape", kShapes, f.shape);
}

bool read_region(Reader& rd, const Value& v, const std::string& p, Region& r) {
    if (!rd.keys(v, p,
                 {"id", "name", "position", "length", "source", "source_offset",
                  "gain_db", "mute", "fade_in", "fade_out"},
                 {"colour", "gain_line", "clip_group", "loop"})) {
        return false;
    }
    if (!rd.id(v, p, "id", r.id)) return false;
    if (!rd.text(v, p, "name", r.name)) return false;
    if (!read_region_colour(rd, v, p, r.colour)) return false;
    if (!rd.frames(v, p, "position", r.position)) return false;
    if (!rd.frames(v, p, "length", r.length)) return false;
    const Value* src = nullptr;
    if (!rd.array(v, p, "source", src)) return false;
    for (std::size_t c = 0; c < src->items().size(); ++c) {
        const Value& e = src->items()[c];
        const std::string sp = index_path(p + ".source", c);
        if (!rd.keys(e, sp, {"id", "channel"})) return false;
        SourceRef ref;
        if (!rd.id(e, sp, "id", ref.source)) return false;
        if (!rd.small(e, sp, "channel", ref.channel)) return false;
        r.channels.push_back(ref);
    }
    if (!rd.frames(v, p, "source_offset", r.source_offset)) return false;
    if (!rd.real(v, p, "gain_db", r.gain_db)) return false;
    if (v.find("gain_line") != nullptr) {
        const Value* line = nullptr;
        if (!rd.array(v, p, "gain_line", line)) return false;
        for (std::size_t i = 0; i < line->items().size(); ++i) {
            const Value& e = line->items()[i];
            const std::string gp = index_path(p + ".gain_line", i);
            GainPoint g;
            if (!rd.keys(e, gp, {"at", "db"}) || !rd.frames(e, gp, "at", g.at) ||
                !rd.real(e, gp, "db", g.db)) {
                return false;
            }
            r.gain_line.push_back(g);
        }
    }
    if (!rd.flag(v, p, "mute", r.mute)) return false;
    if (!read_fade(rd, v, p, "fade_in", r.fade_in)) return false;
    if (!read_fade(rd, v, p, "fade_out", r.fade_out)) return false;
    if (v.find("clip_group") != nullptr && !rd.id(v, p, "clip_group", r.clip_group)) return false;
    if (v.find("loop") != nullptr && !rd.small(v, p, "loop", r.loop)) return false;
    return true;
}

bool read_playlist(Reader& rd, const Value& v, const std::string& p,
                   const SourcePool& pool, std::uint16_t channels, Playlist& pl) {
    if (!rd.keys(v, p, {"id", "name", "regions", "crossfades"}, {"freeze"})) return false;
    if (!rd.id(v, p, "id", pl.id)) return false;
    if (!rd.text(v, p, "name", pl.name)) return false;
    if (!rd.claim(pl.id, v, p)) return false;
    if (const Value* fz = v.find("freeze")) {
        if (rd.version() < 23) {
            return rd.fail(*fz, key_path(p, "freeze"), "version 22 does not define a frozen playlist");
        }
        const std::string fp = key_path(p, "freeze");
        const Value* ins = nullptr;
        PlaylistFreeze f;
        if (!rd.keys(*fz, fp, {"from", "inserts"}) || !rd.id(*fz, fp, "from", f.from) ||
            !rd.array(*fz, fp, "inserts", ins)) {
            return false;
        }
        if (ins->items().size() > kInsertSlots) {
            return rd.fail(*ins, key_path(fp, "inserts"), "holds more inserts than a track has slots");
        }
        for (std::size_t i = 0; i < ins->items().size(); ++i) {
            const Value& e = ins->items()[i];
            std::int64_t n = 0;
            if (!e.is_integer_lexeme() || !e.to_int64(n) || n < 0 || n > kMaxInteger) {
                return rd.fail(e, index_path(key_path(fp, "inserts"), i), "must be an insert id");
            }
            f.inserts.push_back(static_cast<Id>(n));
        }
        pl.freeze = std::move(f);
    }
    const Value* regions = nullptr;
    if (!rd.array(v, p, "regions", regions)) return false;
    for (std::size_t i = 0; i < regions->items().size(); ++i) {
        const Value& rv = regions->items()[i];
        const std::string rp = index_path(p + ".regions", i);
        Region r;
        if (!read_region(rd, rv, rp, r)) return false;
        if (!rd.claim(r.id, rv, rp)) return false;
        pl.regions.push_back(std::move(r));
    }
    const Value* xfades = nullptr;
    if (!rd.array(v, p, "crossfades", xfades)) return false;
    for (std::size_t i = 0; i < xfades->items().size(); ++i) {
        const Value& xv = xfades->items()[i];
        const std::string xp = index_path(p + ".crossfades", i);
        if (!rd.keys(xv, xp, {"left", "right", "length", "align", "shape"})) return false;
        Crossfade x;
        if (!rd.id(xv, xp, "left", x.left)) return false;
        if (!rd.id(xv, xp, "right", x.right)) return false;
        if (!rd.frames(xv, xp, "length", x.length)) return false;
        if (!rd.choice(xv, xp, "align", kAligns, x.align)) return false;
        if (!rd.choice(xv, xp, "shape", kShapes, x.shape)) return false;
        pl.crossfades.push_back(x);
    }
    // Before PR #69 an edge edit or a crossfade clear could leave a fade
    // running into the crossfade at its region's other end, and the
    // interface saved it. The file still opens, with the fade shortened as
    // the edits now shorten it ("Backward compatibility: always").
    for (const detail::FadeFit& f : detail::fit_fades_to_crossfades(pl)) {
        rd.repaired({index_path(p + ".regions", f.region) +
                         (f.fade_in ? ".fade_in.length" : ".fade_out.length"),
                     std::to_string(f.from) + " frames", std::to_string(f.to) + " frames",
                     std::string("the fade ran into the crossfade at the region's ") +
                         (f.fade_in ? "end" : "start") +
                         ", which the engine would otherwise multiply with it"});
    }
    std::string where;
    return rd.checked(detail::playlist_problem(pl, pool, channels, where), v, p, where);
}

bool read_inserts(Reader& rd, const Value& track, const std::string& path, TrackEdit& t,
                  MixState& mix) {
    const Value* list = nullptr;
    if (!rd.array(track, path, "inserts", list)) return false;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path(path + ".inserts", i);
        if (!rd.keys(v, p, {"id", "slot", "plugin", "active", "bypass", "params"},
                     {"state", "key_bus"})) {
            return false;
        }
        Insert in;
        InsertMix m;
        if (!rd.id(v, p, "id", in.id)) return false;
        if (!rd.claim(in.id, v, p)) return false;
        m.insert = in.id;
        std::int64_t slot = 0;
        if (!rd.integer(v, p, "slot", kInsertSlots - 1, slot)) return false;
        in.slot = static_cast<std::uint8_t>(slot);
        const Value& pv = *v.find("plugin");
        const std::string pp = p + ".plugin";
        if (!rd.keys(pv, pp, {"format", "id", "name", "version"})) return false;
        if (!rd.choice(pv, pp, "format", kPluginFormats, in.plugin.format)) return false;
        if (!rd.text(pv, pp, "id", in.plugin.id)) return false;
        if (!rd.text(pv, pp, "name", in.plugin.name)) return false;
        if (!rd.text(pv, pp, "version", in.plugin.version)) return false;
        if (!rd.flag(v, p, "active", in.active)) return false;
        // A bus id the file does not hold is kept: a silent key, shown.
        if (v.find("key_bus") != nullptr && !rd.id(v, p, "key_bus", in.key_bus)) return false;
        if (!rd.flag(v, p, "bypass", m.bypass)) return false;
        const Value* params = nullptr;
        if (!rd.array(v, p, "params", params)) return false;
        // Counted before a value is copied: a file may hold any number, and
        // insert_mix_problem below would only refuse them once all were read.
        if (!rd.checked(detail::insert_param_count_problem(params->items().size()), v, p,
                        "params")) {
            return false;
        }
        for (std::size_t k = 0; k < params->items().size(); ++k) {
            const Value& e = params->items()[k];
            const std::string kp = index_path(p + ".params", k);
            ParamValue pval;
            if (!rd.keys(e, kp, {"key", "value"})) return false;
            if (!rd.text(e, kp, "key", pval.key)) return false;
            if (!rd.real(e, kp, "value", pval.value)) return false;
            m.params.push_back(std::move(pval));
        }
        if (const Value* sv = v.find("state")) {
            const std::string sp = p + ".state";
            if (!rd.keys(*sv, sp, {"file", "sha256", "bytes"}, {"files"})) return false;
            StateRef st;
            std::int64_t bytes = 0;
            if (!rd.text(*sv, sp, "file", st.file)) return false;
            if (!rd.text(*sv, sp, "sha256", st.sha256)) return false;
            if (!rd.integer(*sv, sp, "bytes", kMaxInteger, bytes)) return false;
            st.bytes = static_cast<std::uint64_t>(bytes);
            if (const Value* fv = sv->find("files")) {
                const std::string fp = sp + ".files";
                if (!fv->is_array()) return rd.fail(*fv, fp, "must be an array");
                if (fv->items().empty()) return rd.fail(*fv, fp, "is written only when the state names a file");
                if (fv->items().size() > kMaxPluginFiles) {
                    return rd.fail(*fv, fp, "a state names at most " + std::to_string(kMaxPluginFiles) + " files");
                }
                for (std::size_t k = 0; k < fv->items().size(); ++k) {
                    const Value& e = fv->items()[k];
                    const std::string ep = fp + "[" + std::to_string(k) + "]";
                    PluginFileRef f;
                    std::int64_t fb = 0;
                    if (!rd.keys(e, ep, {"path", "sha256", "bytes"}) || !rd.text(e, ep, "path", f.path) ||
                        !rd.text(e, ep, "sha256", f.sha256) || !rd.integer(e, ep, "bytes", kMaxInteger, fb)) {
                        return false;
                    }
                    f.bytes = static_cast<std::uint64_t>(fb);
                    st.files.push_back(std::move(f));
                }
            }
            m.state = std::move(st);
        }
        std::string where;
        if (!rd.checked(detail::plugin_problem(in.plugin, where), v, p, where)) return false;
        if (!rd.checked(detail::insert_mix_problem(m, in.plugin.format, where), v, p, where)) {
            return false;
        }
        if (!t.inserts.empty() && in.slot <= t.inserts.back().slot) {
            return rd.fail(*v.find("slot"), p + ".slot",
                           in.slot == t.inserts.back().slot
                               ? "slot " + std::to_string(in.slot) + " is used twice"
                               : std::string("inserts must be ordered by slot"));
        }
        t.inserts.push_back(std::move(in));
        mix.inserts.push_back(std::move(m));
    }
    return true;
}

// An aux bus's or the monitor bus's "inserts" (ADR-0244), present only
// when it holds one: a track's rules, the key refused by check_invariants.
bool read_strip_inserts(Reader& rd, const Value& strip, const std::string& path,
                        std::vector<Insert>& out, MixState& mix) {
    if (strip.find("inserts") == nullptr) return true;
    const Value* list = strip.find("inserts");
    if (!list->is_array() || list->items().empty()) {
        return rd.fail(*list, path + ".inserts", "is written only when the strip holds an insert");
    }
    TrackEdit holder;
    if (!read_inserts(rd, strip, path, holder, mix)) return false;
    out = std::move(holder.inserts);
    return true;
}

// "automation": [{"param": "volume", "points": [[at, value], ...]}, ...]
// (ADR-0027 §6), a plugin lane with "insert" and "key", a send lane with
// "send" (§9). The shape only; the strip's check judges the lanes.
bool read_lanes(Reader& rd, const Value& strip, const std::string& path, AutomationLanes& out) {
    const Value* list = nullptr;
    if (!rd.array(strip, path, "automation", list)) return false;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path(path + ".automation", i);
        auto lane = std::make_shared<AutomationLane>();
        const Value* points = nullptr;
        const Value* param = v.is_object() ? v.find("param") : nullptr;
        const std::string name = param != nullptr && param->is_string() ? param->text() : "";
        const bool plugin = name == "plugin";
        const bool send = name == "send_level" || name == "send_pan";
        const bool keys = plugin ? rd.keys(v, p, {"param", "insert", "key", "points"})
                          : send ? rd.keys(v, p, {"param", "send", "points"})
                                 : rd.keys(v, p, {"param", "points"});
        if (!keys || !rd.choice(v, p, "param", kAutomationParams, lane->param) ||
            (plugin && (!rd.id(v, p, "insert", lane->insert) ||
                        !rd.text(v, p, "key", lane->key))) ||
            (send && !rd.id(v, p, "send", lane->send)) || !rd.array(v, p, "points", points)) {
            return false;
        }
        if (points->items().size() > kMaxAutomationPoints) {
            return rd.fail(*points, p + ".points",
                           "a lane holds at most " + std::to_string(kMaxAutomationPoints) +
                               " points");
        }
        lane->points.reserve(points->items().size());
        for (std::size_t k = 0; k < points->items().size(); ++k) {
            const Value& e = points->items()[k];
            std::int64_t at = 0;
            float value = 0.0f;
            if (!e.is_array() || e.items().size() != 2 || !e.items()[0].is_integer_lexeme() ||
                !e.items()[0].to_int64(at) || at < 0 || at > kMaxInteger ||
                !e.items()[1].is_number() || !e.items()[1].to_float(value)) {
                return rd.fail(e, index_path(p + ".points", k), "must be [frame, value]");
            }
            lane->points.push_back(AutomationPoint{at, value});
        }
        out.push_back(std::move(lane));
    }
    return true;
}

bool read_automation(Reader& rd, const Value& track, const std::string& path, TrackEdit& t) {
    if (!read_lanes(rd, track, path, t.automation)) return false;
    std::string where;
    return rd.checked(detail::automation_problem(t, where), track, path, where);
}

// "monitor_bus.automation": the Master's lanes (ADR-0027 §9).
bool read_master_automation(Reader& rd, const Value& root, EditState& edit, MixState& mix) {
    const Value& v = *root.find("monitor_bus");
    const std::string p = "monitor_bus";
    if (!read_strip_inserts(rd, v, p, edit.master_inserts, mix)) return false;
    if (!read_lanes(rd, v, p, edit.master_automation)) return false;
    std::string where;
    return rd.checked(detail::lanes_problem(detail::master_strip(), edit.master_automation, where),
                      v, p, where);
}

bool read_sends(Reader& rd, const Value& strip, const std::string& path,
                std::vector<Send>& sends, MixState& mix) {
    const Value* list = nullptr;
    if (!rd.array(strip, path, "sends", list)) return false;
    for (std::size_t i = 0; list != nullptr && list->is_array() && i < list->items().size(); ++i) {
        const Value& v = list->items()[i];
        const std::string p = index_path(path + ".sends", i);
        if (!rd.keys(v, p, {"id", "slot", "bus", "level_db", "pan", "follow_pan", "mute", "pre"})) {
            return false;
        }
        Send sd;
        SendMix m;
        if (!rd.id(v, p, "id", sd.id)) return false;
        if (!rd.claim(sd.id, v, p)) return false;
        m.send = sd.id;
        std::int64_t slot = 0;
        if (!rd.integer(v, p, "slot", kSendSlots - 1, slot)) return false;
        sd.slot = static_cast<std::uint8_t>(slot);
        if (!rd.id(v, p, "bus", sd.bus)) return false;
        if (!rd.real(v, p, "level_db", m.level_db)) return false;
        if (!rd.real(v, p, "pan", m.pan)) return false;
        if (!rd.flag(v, p, "follow_pan", m.follow_pan)) return false;
        if (!rd.flag(v, p, "mute", m.mute)) return false;
        if (!rd.flag(v, p, "pre", m.pre)) return false;
        std::string where;
        if (!rd.checked(detail::send_mix_problem(m, where), v, p, where)) return false;
        sends.push_back(sd);
        mix.sends.push_back(m);
        // Slot order, unique slots and one send per bus, named here with
        // the send's line; whether the bus exists is check_invariants' to say.
        if (!rd.checked(detail::sends_problem(sends, where), v, p, "")) return false;
    }
    return true;
}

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
                      "automation"},
                     {"hardware", "hardware_width", "implicit", "inserts"})) {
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
        // Whether it names a bus is check_invariants' to say, as a send's.
        if (!rd.id(v, p, "output", b.output)) return false;
        std::string at;
        if (!rd.checked(detail::read_bus_path(v, b, at), v, p, at)) return false;
        std::string where;
        if (!rd.checked(detail::bus_mix_problem(m, where), v, p, where)) return false;
        if (!read_sends(rd, v, p, b.sends, mix)) return false;
        if (!read_strip_inserts(rd, v, p, b.inserts, mix)) return false;
        if (!read_lanes(rd, v, p, b.automation)) return false;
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
                              {"record_safe", "input_unit"});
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
        if (!midi && !read_automation(rd, v, p, *t)) return false;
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

}  // namespace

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
        bv.set("output", id_value(b.output));
        detail::write_bus_path(b, bv);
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
                 {"groups", "vcas", "folders", "key"})) {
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

namespace {

// "SNRLOAD" and the bundle's own version, 1. Then, little-endian: the
// session file's length (u64) and bytes, the number of sequence files
// (u32), and each one's length (u64) and bytes. A file is named by its
// hash, so the bundle carries no names.
constexpr char kBundleMagic[8] = {'S', 'N', 'R', 'L', 'O', 'A', 'D', '\x01'};

void put_u64(std::string& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<char>(v >> (8 * i)));
}

void put_u32(std::string& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i)));
}

bool get_le(std::string_view in, std::size_t& at, int bytes, std::uint64_t& out) {
    if (in.size() - at < static_cast<std::size_t>(bytes)) return false;
    out = 0;
    for (int i = 0; i < bytes; ++i) {
        out |= static_cast<std::uint64_t>(static_cast<unsigned char>(in[at + i])) << (8 * i);
    }
    at += static_cast<std::size_t>(bytes);
    return true;
}

class BundleSource : public SequenceSource {
public:
    void add(std::string_view bytes) { files_[midi_sequence_file(sha256_hex(bytes))] = bytes; }
    bool read(const std::string& file, std::string& bytes, std::string& why) override {
        const auto it = files_.find(file);
        if (it == files_.end()) {
            why = "the interface did not send it: its file was missing there too";
            return false;
        }
        bytes.assign(it->second.data(), it->second.size());
        return true;
    }

private:
    std::unordered_map<std::string, std::string_view> files_;
};

}  // namespace

bool encode_session_bundle(const Snapshot& s, const WriteInfo& info, std::string& out,
                           std::string& error, SequenceDigests* digests) {
    SequenceDigests local;
    if (digests == nullptr) digests = &local;
    std::string session;
    if (!serialize(s, info, session, error, digests)) return false;
    std::vector<NamedSequence> named = named_sequences(s, *digests);
    std::uint32_t count = 0;
    for (const NamedSequence& n : named) count += n.data->missing ? 0 : 1;
    out.assign(kBundleMagic, sizeof kBundleMagic);
    put_u64(out, session.size());
    out += session;
    put_u32(out, count);
    for (NamedSequence& n : named) {
        if (n.data->missing) continue;
        if (n.encoded.empty()) n.encoded = encode_sequence(*n.data);
        put_u64(out, n.encoded.size());
        out += n.encoded;
    }
    return true;
}

bool decode_session_bundle(std::string_view bytes, Loaded& out, LoadError& error) {
    if (bytes.size() < sizeof kBundleMagic ||
        std::memcmp(bytes.data(), kBundleMagic, sizeof kBundleMagic) != 0) {
        return deserialize(bytes, out, error);
    }
    error = LoadError{};
    std::size_t at = sizeof kBundleMagic;
    std::uint64_t length = 0, count = 0;
    if (!get_le(bytes, at, 8, length) || length > bytes.size() - at) {
        error.message = "session bundle: the session file is cut short";
        return false;
    }
    const std::string_view session = bytes.substr(at, static_cast<std::size_t>(length));
    at += static_cast<std::size_t>(length);
    if (!get_le(bytes, at, 4, count) || count > (bytes.size() - at) / 8) {
        error.message = "session bundle: the sequence count is cut short or too large";
        return false;
    }
    BundleSource source;
    for (std::uint64_t i = 0; i < count; ++i) {
        if (!get_le(bytes, at, 8, length) || length > bytes.size() - at) {
            error.message = "session bundle: sequence file " + std::to_string(i) + " is cut short";
            return false;
        }
        source.add(bytes.substr(at, static_cast<std::size_t>(length)));
        at += static_cast<std::size_t>(length);
    }
    if (at != bytes.size()) {
        error.message = "session bundle: bytes after the last sequence file";
        return false;
    }
    return deserialize(session, out, error, &source);
}

// --- a Load in parts (ADR-0015 §4) -------------------------------------------

namespace {

// "SNRLIDX" and its version, 1, then the number of sequences (u32) and how
// many chunks of the table each holds (u64 each), in table order; the bare
// session file is the rest.
constexpr char kLoadIndexMagic[8] = {'S', 'N', 'R', 'L', 'I', 'D', 'X', '\x01'};

}  // namespace

bool encode_load_parts(const Snapshot& s, const WriteInfo& info, std::string& load,
                       std::vector<std::string>& parts, std::string& error,
                       SequenceDigests* digests, std::size_t max_part_bytes) {
    SequenceDigests local;
    if (digests == nullptr) digests = &local;
    std::string session;
    if (!serialize(s, info, session, error, digests)) return false;
    const std::vector<NamedSequence> named = named_sequences(s, *digests);
    std::vector<const MidiChunk*> table;
    std::string index;
    std::uint32_t sequences = 0;
    for (const NamedSequence& n : named) {
        if (n.data->missing) continue;
        std::uint64_t chunks = 0;
        for (const MidiSpineNode& node : n.data->spine()) {
            for (const MidiSpineEntry& e : node.leaf->chunks) {
                table.push_back(e.chunk.get());
                ++chunks;
            }
        }
        put_u64(index, chunks);
        ++sequences;
    }
    std::vector<std::string> out;
    if (!encode_chunk_parts(table, max_part_bytes, out, error)) return false;
    std::string bytes(kLoadIndexMagic, sizeof kLoadIndexMagic);
    put_u32(bytes, sequences);
    bytes += index;
    bytes += session;
    load = std::move(bytes);
    parts = std::move(out);
    return true;
}

bool is_load_in_parts(std::string_view load) {
    return load.size() >= sizeof kLoadIndexMagic &&
           std::memcmp(load.data(), kLoadIndexMagic, sizeof kLoadIndexMagic) == 0;
}

LoadParts::LoadParts(std::uint64_t max_entries) : max_entries_(max_entries) {}

bool LoadParts::add(std::string_view part, std::string& why) {
    const std::size_t before = table_.size();
    std::string error;
    // Leaves the table as it was when it fails.
    if (!decode_chunk_part(part, table_, error)) {
        why = "a part of the session's MIDI: " + error;
        return false;
    }
    std::uint64_t entries = entries_;
    for (std::size_t i = before; i < table_.size(); ++i) entries += table_[i]->data.entries();
    if (entries > max_entries_) {
        table_.resize(before);
        why = "the session's MIDI holds more than this engine's midi_max_entries of " +
              std::to_string(max_entries_) + " notes and events; raise the setting to open it";
        return false;
    }
    entries_ = entries;
    return true;
}

bool LoadParts::open(std::string_view load, std::string_view& session_file, std::string& why) {
    if (!is_load_in_parts(load)) {
        why = "the Load after its parts carries no index of them";
        return false;
    }
    std::size_t at = sizeof kLoadIndexMagic;
    std::uint64_t count = 0;
    if (!get_le(load, at, 4, count) || count > (load.size() - at) / 8) {
        why = "the Load's index is cut short";
        return false;
    }
    std::vector<std::uint64_t> sizes(static_cast<std::size_t>(count));
    std::uint64_t named = 0;
    for (std::uint64_t& n : sizes) {
        get_le(load, at, 8, n);
        if (n > table_.size() - named) {
            why = "the Load's index names more chunks than its parts brought (" +
                  std::to_string(table_.size()) + ")";
            return false;
        }
        named += n;
    }
    if (named != table_.size()) {
        why = "the Load's index names " + std::to_string(named) + " chunks and its parts brought " +
              std::to_string(table_.size());
        return false;
    }
    std::size_t next = 0;
    for (std::size_t s = 0; s < sizes.size(); ++s) {
        const std::size_t end = next + static_cast<std::size_t>(sizes[s]);
        std::vector<std::shared_ptr<const MidiSpineLeaf>> leaves;
        while (next < end) {
            const std::int64_t leaf = table_[next]->index / kMidiLeafChunks;
            std::vector<std::shared_ptr<const MidiChunk>> in_leaf;
            while (next < end && table_[next]->index / kMidiLeafChunks == leaf) {
                in_leaf.push_back(std::move(table_[next++]));
            }
            std::shared_ptr<const MidiSpineLeaf> l;
            if (!MidiSequence::make_leaf(std::move(in_leaf), l, why)) {
                why = "sequence " + std::to_string(s) + " of the Load: " + why;
                return false;
            }
            leaves.push_back(std::move(l));
        }
        auto seq = std::make_shared<MidiSequence>();
        std::string where;
        if (!MidiSequence::from_leaves(std::move(leaves), *seq, why)) {
            why = "sequence " + std::to_string(s) + " of the Load: " + why;
            return false;
        }
        why = detail::sequence_problem(*seq, where);
        if (!why.empty()) {
            why = "sequence " + std::to_string(s) + " of the Load: " + where + ": " + why;
            return false;
        }
        // Its name is the hash of the file it would be, as a bundle's is.
        const std::string bytes = encode_sequence(*seq);
        files_.emplace(sha256_hex(bytes), File{bytes.size(), std::move(seq)});
    }
    table_.clear();
    table_.shrink_to_fit();
    session_file = load.substr(at);
    return true;
}

bool LoadParts::read(const std::string&, std::string&, std::string& why) {
    why = "the interface did not send it: its file was missing there too";
    return false;
}

std::shared_ptr<const MidiSequence> LoadParts::decoded(const std::string& sha256,
                                                       std::uint64_t& bytes) {
    const auto it = files_.find(sha256);
    if (it == files_.end()) return nullptr;
    bytes = it->second.bytes;
    return it->second.seq;
}

}  // namespace sonora::model
