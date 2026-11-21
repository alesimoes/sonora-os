// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/assistant/feature_bundle_json.h"

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "sonora/json/json.h"

namespace sonora::assistant {
namespace {

using json::Value;

Value num(double d) {
    return Value::number_float(static_cast<float>(d));
}

Value id(std::uint64_t v) {
    return Value::integer(static_cast<std::int64_t>(v));
}

Value names(const std::vector<std::string>& v) {
    Value a = Value::array();
    for (const auto& s : v) a.push(Value::string(s));
    return a;
}

Value measurements(const Measurements& m) {
    Value o = Value::object();
    o.set("measured", Value::boolean(m.measured));
    o.set("integrated_lufs", num(m.integrated_lufs));
    o.set("true_peak_dbtp", num(m.true_peak_dbtp));
    o.set("loudness_range_lu", num(m.loudness_range_lu));
    o.set("crest_db", num(m.crest_db));
    o.set("correlation", num(m.correlation));
    Value b = Value::array();
    for (double v : m.band_db) b.push(num(v));
    o.set("band_db", std::move(b));
    return o;
}

Value track(const TrackFeatures& t) {
    Value o = Value::object();
    o.set("id", id(t.track_id));
    o.set("name", Value::string(t.name));
    o.set("channels", Value::integer(t.channels));
    o.set("gain_db", num(t.gain_db));
    o.set("pan", num(t.pan));
    o.set("muted", Value::boolean(t.muted));
    o.set("inserts", names(t.inserts));
    Value sends = Value::array();
    for (const auto& s : t.sends) {
        Value so = Value::object();
        so.set("id", id(s.send_id));
        so.set("bus", id(s.bus_id));
        so.set("level_db", num(s.level_db));
        so.set("pre_fader", Value::boolean(s.pre_fader));
        sends.push(std::move(so));
    }
    o.set("sends", std::move(sends));
    o.set("measurements", measurements(t.measured));
    return o;
}

Value bus(const BusFeatures& b) {
    Value o = Value::object();
    o.set("id", id(b.bus_id));
    o.set("name", Value::string(b.name));
    o.set("gain_db", num(b.gain_db));
    o.set("inserts", names(b.inserts));
    return o;
}

// Reads one object's keys, each once, and refuses what is left over; the
// first problem wins and names its key path.
class Fields {
public:
    Fields(const Value& v, std::string path, std::string& error)
        : v_(v), path_(std::move(path)), error_(error) {
        if (!v.is_object()) fail(path_, "is not an object");
    }

    const Value* get(const char* key, Value::Type type) {
        if (!error_.empty()) return nullptr;
        seen_.insert(key);
        const Value* f = v_.find(key);
        if (f == nullptr) return fail(key, "is missing");
        if (f->type() != type) return fail(key, "has the wrong type");
        return f;
    }

    void number(const char* key, double& out) {
        const Value* f = get(key, Value::Type::Number);
        if (f != nullptr && !f->to_double(out)) fail(key, "is out of range");
    }

    void integer(const char* key, std::uint64_t& out, std::uint64_t min, std::uint64_t max) {
        const Value* f = get(key, Value::Type::Number);
        std::int64_t n = 0;
        if (f == nullptr) return;
        if (!f->to_int64(n) || n < 0 || static_cast<std::uint64_t>(n) < min ||
            static_cast<std::uint64_t>(n) > max) {
            fail(key, "is not an integer in range");
            return;
        }
        out = static_cast<std::uint64_t>(n);
    }

    void boolean(const char* key, bool& out) {
        const Value* f = get(key, Value::Type::Bool);
        if (f != nullptr) out = f->as_bool();
    }

    void string(const char* key, std::string& out) {
        const Value* f = get(key, Value::Type::String);
        if (f != nullptr) out = f->text();
    }

    void strings(const char* key, std::vector<std::string>& out, std::size_t cap) {
        const Value* f = get(key, Value::Type::Array);
        if (f == nullptr) return;
        if (f->items().size() > cap) {
            fail(key, "has more entries than its cap");
            return;
        }
        for (const Value& s : f->items()) {
            if (!s.is_string()) {
                fail(key, "holds a value that is not a string");
                return;
            }
            out.push_back(s.text());
        }
    }

    // Call last: a key nobody asked for is an error.
    bool finish() {
        if (!error_.empty()) return false;
        for (const auto& m : v_.members()) {
            if (seen_.count(m.first) == 0) {
                fail(m.first.c_str(), "is not a bundle key");
                return false;
            }
        }
        return true;
    }

    const std::string& path() const { return path_; }

private:
    const Value* fail(const std::string& key, const char* what) {
        if (error_.empty()) error_ = (key == path_ ? path_ : path_ + "." + key) + " " + what;
        return nullptr;
    }

    const Value& v_;
    std::string path_;
    std::string& error_;
    std::set<std::string> seen_;
};

bool read_measurements(const Value& v, const std::string& path, Measurements& m,
                       std::string& error) {
    Fields f(v, path, error);
    f.boolean("measured", m.measured);
    f.number("integrated_lufs", m.integrated_lufs);
    f.number("true_peak_dbtp", m.true_peak_dbtp);
    f.number("loudness_range_lu", m.loudness_range_lu);
    f.number("crest_db", m.crest_db);
    f.number("correlation", m.correlation);
    if (const Value* b = f.get("band_db", Value::Type::Array)) {
        if (b->items().size() != kBands) {
            error = path + ".band_db is not " + std::to_string(kBands) + " bands";
            return false;
        }
        for (std::size_t i = 0; i < kBands; ++i) {
            if (!b->items()[i].is_number() || !b->items()[i].to_double(m.band_db[i])) {
                error = path + ".band_db holds a value that is not a number";
                return false;
            }
        }
    }
    return f.finish();
}

const std::uint64_t kMaxId = static_cast<std::uint64_t>(INT64_MAX);

bool read_send(const Value& v, const std::string& path, SendFeatures& s, std::string& error) {
    Fields f(v, path, error);
    f.integer("id", s.send_id, 1, kMaxId);
    f.integer("bus", s.bus_id, 1, kMaxId);
    f.number("level_db", s.level_db);
    f.boolean("pre_fader", s.pre_fader);
    return f.finish();
}

bool read_track(const Value& v, const std::string& path, TrackFeatures& t, std::string& error) {
    Fields f(v, path, error);
    std::uint64_t channels = 0;
    f.integer("id", t.track_id, 1, kMaxId);
    f.string("name", t.name);
    f.integer("channels", channels, 1, 64);
    t.channels = static_cast<std::uint16_t>(channels);
    f.number("gain_db", t.gain_db);
    f.number("pan", t.pan);
    f.boolean("muted", t.muted);
    f.strings("inserts", t.inserts, kMaxBundleInserts);
    if (const Value* sends = f.get("sends", Value::Type::Array)) {
        if (sends->items().size() > kMaxBundleSends) {
            error = path + ".sends has more entries than its cap";
            return false;
        }
        for (std::size_t i = 0; i < sends->items().size(); ++i) {
            t.sends.emplace_back();
            if (!read_send(sends->items()[i], path + ".sends[" + std::to_string(i) + "]",
                           t.sends.back(), error)) {
                return false;
            }
        }
    }
    if (const Value* m = f.get("measurements", Value::Type::Object)) {
        if (!read_measurements(*m, path + ".measurements", t.measured, error)) return false;
    }
    return f.finish();
}

bool read_bus(const Value& v, const std::string& path, BusFeatures& b, std::string& error) {
    Fields f(v, path, error);
    f.integer("id", b.bus_id, 1, kMaxId);
    f.string("name", b.name);
    f.number("gain_db", b.gain_db);
    f.strings("inserts", b.inserts, kMaxBundleInserts);
    return f.finish();
}

template <typename T, typename Read>
bool read_list(Fields& f, const char* key, std::size_t cap, std::vector<T>& out, Read read,
               std::string& error) {
    const Value* list = f.get(key, Value::Type::Array);
    if (list == nullptr) return error.empty();
    if (list->items().size() > cap) {
        error = std::string(key) + " has more entries than its cap";
        return false;
    }
    for (std::size_t i = 0; i < list->items().size(); ++i) {
        out.emplace_back();
        if (!read(list->items()[i], std::string(key) + "[" + std::to_string(i) + "]",
                  out.back(), error)) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool encode_bundle_json(const FeatureBundle& bundle, std::string& out, std::string& error) {
    out.clear();
    bool utf8 = json::valid_utf8(bundle.intent);
    for (const auto& t : bundle.tracks) {
        utf8 = utf8 && json::valid_utf8(t.name);
        for (const auto& s : t.inserts) utf8 = utf8 && json::valid_utf8(s);
    }
    for (const auto& b : bundle.buses) {
        utf8 = utf8 && json::valid_utf8(b.name);
        for (const auto& s : b.inserts) utf8 = utf8 && json::valid_utf8(s);
    }
    if (!utf8) {
        error = "a bundle name that is not valid UTF-8";
        return false;
    }
    Value root = Value::object();
    root.set("base_revision", id(bundle.base_revision));
    root.set("sample_rate", num(bundle.sample_rate));
    root.set("intent", Value::string(bundle.intent));
    root.set("mix", measurements(bundle.mix));
    Value tracks = Value::array();
    for (const auto& t : bundle.tracks) tracks.push(track(t));
    root.set("tracks", std::move(tracks));
    Value buses = Value::array();
    for (const auto& b : bundle.buses) buses.push(bus(b));
    root.set("buses", std::move(buses));
    return json::write(root, out, error);
}

bool decode_bundle_json(std::string_view text, FeatureBundle& out, std::string& error) {
    error.clear();
    Value root;
    json::Error parse_error;
    if (!json::parse(text, root, parse_error)) {
        error = "bundle is not JSON: " + parse_error.message;
        return false;
    }
    FeatureBundle b;
    Fields f(root, "bundle", error);
    f.integer("base_revision", b.base_revision, 0, kMaxId);
    f.number("sample_rate", b.sample_rate);
    f.string("intent", b.intent);
    if (const Value* mix = f.get("mix", Value::Type::Object)) {
        if (!read_measurements(*mix, "mix", b.mix, error)) return false;
    }
    if (!read_list(f, "tracks", kMaxBundleTracks, b.tracks, read_track, error) ||
        !read_list(f, "buses", kMaxBundleBuses, b.buses, read_bus, error) || !f.finish()) {
        return false;
    }
    out = std::move(b);
    return true;
}

}  // namespace sonora::assistant
