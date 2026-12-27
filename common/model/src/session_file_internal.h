// Private to the session file reader and writer: the pieces shared by the
// session_file_*.cpp units that split session_file.cpp by domain.
#pragma once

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
#include "click_bus_codec.h"
#include "input_stage_io.h"
#include "midi_json.h"
#include "session_migrations.h"
#include "track_filters_io.h"
#include "sonora/json/json.h"
#include "sonora/model/musical_map.h"
#include "sonora/sha256.h"

namespace sonora::model::sfio {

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

// kMigrations[v - 1] turns a version-v tree into version v + 1, in place: a
// pure function on the parsed tree (session-format.md, "Versioning"). Each
// gets a frozen fixture in common/model/tests/fixtures that must load
// forever. What a step had to change rather than fill in, it reports in
// `repairs`, by key path with the old and the new value, for the opener to show.
using Migration = bool (*)(Value& root, std::vector<Repair>& repairs, std::string& error);

std::string index_path(const std::string& path, std::size_t i);
std::string key_path(const std::string& path, const char* key);
const Value* node_at(const Value* base, const std::string& where);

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

bool v1_to_v2(Value& root, std::vector<Repair>&, std::string& error);
bool v2_to_v3(Value& root, std::vector<Repair>&, std::string& error);
bool v3_to_v4(Value& root, std::vector<Repair>& repairs, std::string&);
bool v4_to_v5(Value& root, std::vector<Repair>&, std::string& error);
bool v5_to_v6(Value& root, std::vector<Repair>& repairs, std::string& error);
bool v6_to_v7(Value& root, std::vector<Repair>&, std::string& error);
bool v7_to_v8(Value& root, std::vector<Repair>&, std::string& error);
bool v8_to_v9(Value& root, std::vector<Repair>&, std::string& error);
bool v9_to_v10(Value& root, std::vector<Repair>&, std::string& error);
bool v10_to_v11(Value& root, std::vector<Repair>&, std::string& error);
bool v11_to_v12(Value& root, std::vector<Repair>&, std::string& error);
bool v12_to_v13(Value& root, std::vector<Repair>&, std::string& error);
bool v13_to_v14(Value& root, std::vector<Repair>&, std::string& error);
bool v14_to_v15(Value& root, std::vector<Repair>&, std::string& error);
bool v15_to_v16(Value& root, std::vector<Repair>&, std::string& error);
bool v16_to_v17(Value& root, std::vector<Repair>&, std::string& error);
bool v17_to_v18(Value& root, std::vector<Repair>&, std::string& error);
bool v18_to_v19(Value& root, std::vector<Repair>&, std::string& error);
bool v23_to_v24(Value& root, std::vector<Repair>&, std::string& error);
bool v19_to_v20(Value& root, std::vector<Repair>&, std::string& error);
bool v24_to_v25(Value& root, std::vector<Repair>&, std::string& error);
bool v25_to_v26(Value& root, std::vector<Repair>&, std::string& error);
bool v26_to_v27(Value& root, std::vector<Repair>&, std::string& error);
Value integer(std::int64_t n);
Value id_value(Id id);
Value pair(std::int64_t a, std::int64_t b);
Value fade_value(const Fade& f);
Value region_value(const Region& r);
Value source_value(const Source& s);
Value midi_source_value(const MidiSource& s);
Value port_value(const std::string& port, std::uint8_t channel);
Value sequence_ref_value(const SequenceFileRef& ref);
Value midi_region_value(const MidiRegion& r, SequenceDigests& digests);
Value insert_value(const Insert& in, const InsertMix& m);
Value send_value(const Send& sd, const SendMix& m);
Value lanes_value(const AutomationLanes& lanes);
std::string index_path(const std::string& path, std::size_t i);
std::string key_path(const std::string& path, const char* key);
const Value* node_at(const Value* base, const std::string& where);
bool read_settings(Reader& rd, const Value& root, SessionSettings& s);
bool read_bus(Reader& rd, const Value& root, MonitorBus& b);
bool read_sources(Reader& rd, const Value& root, SourcePool& pool);
bool read_midi_sources(Reader& rd, const Value& root, SourcePool& pool);
bool read_inline_sequence(Reader& rd, const Value& data, const std::string& p, MidiRegion& r);
bool read_sequence_ref(Reader& rd, const Value& data, const std::string& p, SequenceFiles& files,
                       MidiRegion& r);
bool read_region_colour(Reader& rd, const Value& v, const std::string& p, std::uint8_t& out);
bool read_midi_region(Reader& rd, const Value& v, const std::string& p, const SourcePool& pool,
                      SequenceFiles& files, MidiRegion& r);
bool read_midi_playlist(Reader& rd, const Value& v, const std::string& p, const SourcePool& pool,
                        SequenceFiles& files, MidiPlaylist& pl);
bool read_port(Reader& rd, const Value& track, const std::string& path, const char* key,
               std::string& port, std::uint8_t& channel);
bool read_fade(Reader& rd, const Value& region, const std::string& path, const char* key,
               Fade& f);
bool read_region(Reader& rd, const Value& v, const std::string& p, Region& r);
bool read_playlist(Reader& rd, const Value& v, const std::string& p,
                   const SourcePool& pool, std::uint16_t channels, Playlist& pl);
bool read_inserts(Reader& rd, const Value& track, const std::string& path, TrackEdit& t,
                  MixState& mix);
bool read_strip_inserts(Reader& rd, const Value& strip, const std::string& path,
                        std::vector<Insert>& out, MixState& mix);
bool read_lanes(Reader& rd, const Value& strip, const std::string& path, AutomationLanes& out);
bool read_automation(Reader& rd, const Value& track, const std::string& path, TrackEdit& t,
                     TrackMix& m);
// Below format 36, the strip's volume lanes made offsets on gain_db (ADR-0373).
void migrate_strip_volume(Reader& rd, const std::string& path, AutomationLanes& lanes,
                          float& gain_db, bool played);
bool read_master_automation(Reader& rd, const Value& root, EditState& edit, MixState& mix);
bool read_sends(Reader& rd, const Value& strip, const std::string& path,
                std::vector<Send>& sends, MixState& mix);
bool read_groups(Reader& rd, const Value& root, EditState& edit);
bool read_member_ids(Reader& rd, const Value& v, const std::string& p, std::vector<Id>& out);
bool read_vcas_and_folders(Reader& rd, const Value& root, EditState& edit, MixState& mix);
bool read_buses(Reader& rd, const Value& root, EditState& edit, MixState& mix);
bool read_tracks(Reader& rd, const Value& root, const SourcePool& pool, SequenceFiles& files,
                 EditState& edit, MixState& mix);
bool read_markers(Reader& rd, const Value& root, MarkerList& out);
bool carried(Value&, std::vector<Repair>&, std::string&);
bool migrate(Value& root, std::int64_t from, std::vector<Repair>& repairs,
             std::string& error);
bool v22_to_v23(Value&, std::vector<Repair>&, std::string&);

}  // namespace sonora::model::sfio
