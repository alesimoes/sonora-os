#include "session_file_internal.h"

#include <cstdio>

#include "sonora/model/automation_migrate_36.h"

namespace sonora::model::sfio {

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

namespace {

std::string db_text(float db) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f dB", static_cast<double>(db));
    return buf;
}

}  // namespace

// A file older than 36 (ADR-0373): the strip's absolute Volume lane, and a
// track's VolumeTrim on top of it, become one offset lane on its fader. Only
// a fader at -inf under a lane changes what the file says the fader is, and
// in Off that track then plays at the new base: a held repair says so.
void migrate_strip_volume(Reader& rd, const std::string& path, AutomationLanes& lanes,
                          float& gain_db, bool played) {
    if (rd.version() >= 36) return;
    const float was = gain_db;
    const VolumeOffsetMigration m = migrate_volume_lanes(lanes, gain_db, played);
    if (!m.base_raised) return;
    const std::string why =
        "volume automation is now an offset on the fader (ADR-0373); a fader at -inf under a "
        "volume lane it played is raised to the lane's loudest point so the lane still plays "
        "as it did";
    rd.repaired({path + ".gain_db", was <= kMinGainDb ? std::string("-inf") : db_text(was),
                 db_text(m.base_db), why});
}

bool read_automation(Reader& rd, const Value& track, const std::string& path, TrackEdit& t,
                     TrackMix& m) {
    if (!read_lanes(rd, track, path, t.automation)) return false;
    // Off and Write played the fader, not the lane, before 36 (ADR-0027 §3).
    const bool played =
        m.automation != AutomationMode::Off && m.automation != AutomationMode::Write;
    migrate_strip_volume(rd, path, t.automation, m.gain_db, played);
    std::string where;
    return rd.checked(detail::automation_problem(t, where), track, path, where);
}

// "monitor_bus.automation": the Master's lanes (ADR-0027 §9).
bool read_master_automation(Reader& rd, const Value& root, EditState& edit, MixState& mix) {
    const Value& v = *root.find("monitor_bus");
    const std::string p = "monitor_bus";
    if (!read_strip_inserts(rd, v, p, edit.master_inserts, mix)) return false;
    if (!read_lanes(rd, v, p, edit.master_automation)) return false;
    migrate_strip_volume(rd, p, edit.master_automation, mix.bus.gain_db, false);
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

}  // namespace sonora::model::sfio
