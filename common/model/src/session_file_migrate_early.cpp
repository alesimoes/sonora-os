#include "session_file_internal.h"

namespace sonora::model::sfio {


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

}  // namespace sonora::model::sfio
