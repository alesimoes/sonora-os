#include "session_file_internal.h"

namespace sonora::model::sfio {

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
     detail::v29_to_v30, detail::v30_to_v31, detail::v31_to_v32, detail::v32_to_v33,
     carried, detail::v34_to_v35, carried, detail::v36_to_v37, detail::v37_to_v38,
     detail::v38_to_v39}};

bool migrate(Value& root, std::int64_t from, std::vector<Repair>& repairs,
             std::string& error) {
    for (std::int64_t v = from; v < kFormatVersion; ++v) {
        if (!kMigrations[static_cast<std::size_t>(v - 1)](root, repairs, error)) return false;
    }
    return true;
}

}  // namespace sonora::model::sfio
