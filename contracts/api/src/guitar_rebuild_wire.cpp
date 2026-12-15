// SPDX-License-Identifier: GPL-3.0-or-later
//
// The JSON form of a Guitar Rebuild proposal (ADR-0379) and its range checks.
#include "sonora/api/guitar_rebuild.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <utility>

#include "guitar_rebuild_curve_wire.h"
#include "guitar_rebuild_render_wire.h"
#include "json_lite.h"

namespace sonora::api {

namespace {

using json_lite::Value;

struct RegionInfo {
    const char* name;
    double low, high;
};
constexpr RegionInfo kRegions[kRebuildRegionCount] = {
    {"low", 80, 150},          {"body", 150, 500},  {"low_mid", 500, 1200},
    {"presence", 1200, 3500},  {"bite", 3500, 5000}, {"fizz", 5000, 9000}};

constexpr const char* kEqKinds[] = {"bell", "low_shelf", "high_shelf", "high_pass", "low_pass"};
constexpr const char* kStops[] = {"within_tolerance", "precision_exhausted", "band_cap_reached"};

// --- writing ---------------------------------------------------------------

void key(std::string& o, const char* k) {
    json_lite::write_string(o, k);
    o += ':';
}
void num(std::string& o, const char* k, double v) {
    key(o, k);
    json_lite::write_number(o, v);
}
void values(std::string& o, const char* k, const RegionValues& v) {
    key(o, k);
    o += '[';
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) o += ',';
        json_lite::write_number(o, v[i]);
    }
    o += ']';
}
void measure(std::string& o, const RebuildMeasure& m) {
    o += '{';
    values(o, "band_db", m.band_db);
    o += ',';
    values(o, "side_db", m.side_db);
    o += ',';
    num(o, "mud_index_db", m.mud_index_db);
    o += ',';
    num(o, "harsh_index_db", m.harsh_index_db);
    o += ',';
    num(o, "crest_db", m.crest_db);
    o += ',';
    key(o, "curve");
    write_rebuild_curve(o, m.curve);
    o += '}';
}

// --- reading ---------------------------------------------------------------

// Reads an object's members by name, refusing unknown and missing keys.
class Fields {
public:
    Fields(const Value& v, const char* where, std::string& why) : v_(v), where_(where), why_(why) {}

    bool is_object() {
        if (v_.type == Value::Type::Object) return true;
        return fail("", "is not an object");
    }
    const Value* get(const char* k, Value::Type t) {
        for (const auto& m : v_.members) {
            if (m.first != k) continue;
            if (m.second.type != t) {
                fail(k, "has the wrong type");
                return nullptr;
            }
            return &m.second;
        }
        fail(k, "is missing");
        return nullptr;
    }
    bool number(const char* k, double& out) {
        const Value* x = get(k, Value::Type::Number);
        if (!x) return false;
        out = x->number;
        return true;
    }
    bool only(std::initializer_list<const char*> known) {
        for (const auto& m : v_.members) {
            bool ok = false;
            for (const char* k : known) ok = ok || m.first == k;
            if (!ok) return fail(m.first.c_str(), "is an unknown key");
        }
        return true;
    }
    bool fail(const char* k, const char* what) {
        why_ = std::string(where_) + (*k ? std::string(".") + k : std::string()) + " " + what;
        return false;
    }

private:
    const Value& v_;
    const char* where_;
    std::string& why_;
};

bool read_values(Fields& f, const char* k, RegionValues& out) {
    const Value* a = f.get(k, Value::Type::Array);
    if (!a) return false;
    if (a->items.size() != kRebuildRegionCount) return f.fail(k, "needs 6 numbers");
    for (std::size_t i = 0; i < kRebuildRegionCount; ++i) {
        if (a->items[i].type != Value::Type::Number) return f.fail(k, "needs 6 numbers");
        out[i] = a->items[i].number;
    }
    return true;
}

bool read_measure(const Value& v, const char* where, RebuildMeasure& m, std::string& why) {
    Fields f(v, where, why);
    const Value* curve = nullptr;
    return f.is_object() &&
           f.only({"band_db", "side_db", "mud_index_db", "harsh_index_db", "crest_db", "curve"}) &&
           read_values(f, "band_db", m.band_db) && read_values(f, "side_db", m.side_db) &&
           f.number("mud_index_db", m.mud_index_db) &&
           f.number("harsh_index_db", m.harsh_index_db) && f.number("crest_db", m.crest_db) &&
           (curve = f.get("curve", Value::Type::Object)) != nullptr &&
           read_rebuild_curve(*curve, where, m.curve, why);
}

bool read_band(const Value& v, RebuildEqBand& b, std::string& why) {
    Fields f(v, "corrective_eq[]", why);
    if (!f.is_object() || !f.only({"kind", "freq_hz", "gain_db", "q"})) return false;
    const Value* kind = f.get("kind", Value::Type::String);
    if (!kind) return false;
    bool found = false;
    for (unsigned k = 0; k < sizeof kEqKinds / sizeof *kEqKinds; ++k) {
        if (kind->text == kEqKinds[k]) {
            b.kind = static_cast<RebuildEqKind>(k);
            found = true;
        }
    }
    if (!found) return f.fail("kind", "is not a band kind");
    return f.number("freq_hz", b.freq_hz) && f.number("gain_db", b.gain_db) && f.number("q", b.q);
}

bool read_layer(const Value& v, RebuildLayer& l, std::string& why) {
    Fields f(v, "layers[]", why);
    if (!f.is_object() || !f.only({"name", "low_hz", "high_hz", "notch", "notch_hz", "notch_db",
                                   "notch_q", "drive_db", "send_db", "width_pct"}))
        return false;
    const Value* name = f.get("name", Value::Type::String);
    const Value* notch = f.get("notch", Value::Type::Bool);
    if (!name || !notch) return false;
    l.name = name->text;
    l.notch = notch->boolean;
    return f.number("low_hz", l.low_hz) && f.number("high_hz", l.high_hz) &&
           f.number("notch_hz", l.notch_hz) && f.number("notch_db", l.notch_db) &&
           f.number("notch_q", l.notch_q) && f.number("drive_db", l.drive_db) &&
           f.number("send_db", l.send_db) && f.number("width_pct", l.width_pct);
}

bool read_prediction(const Value& v, RebuildPrediction& p, std::string& why) {
    Fields f(v, "predicted", why);
    if (!f.is_object() || !f.only({"measure", "loudness_delta_lu", "low_mono_correlation",
                                   "iterations", "stop"}))
        return false;
    const Value* m = f.get("measure", Value::Type::Object);
    double iterations = 0;
    if (!m || !read_measure(*m, "predicted.measure", p.measure, why) ||
        !f.number("loudness_delta_lu", p.loudness_delta_lu) ||
        !f.number("low_mono_correlation", p.low_mono_correlation) ||
        !f.number("iterations", iterations))
        return false;
    if (!(iterations >= 1 && iterations <= kMaxRebuildIterations) ||
        iterations != std::floor(iterations))
        return f.fail("iterations", "is outside 1..1000");
    p.iterations = static_cast<unsigned>(iterations);
    const Value* stop = f.get("stop", Value::Type::String);
    if (!stop) return false;
    for (unsigned k = 0; k < sizeof kStops / sizeof *kStops; ++k)
        if (stop->text == kStops[k]) {
            p.stop = static_cast<RebuildStop>(k);
            return true;
        }
    return f.fail("stop", "is not a stop reason");
}

// --- ranges ----------------------------------------------------------------

bool in(double v, double lo, double hi) { return std::isfinite(v) && v >= lo && v <= hi; }

bool refuse(std::string& why, const std::string& what) {
    why = what;
    return false;
}

bool good_text(const std::string& s) {
    if (s.empty() || s.size() > kMaxRebuildText) return false;
    for (const char c : s)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) return false;
    return true;
}

bool finite_measure(const RebuildMeasure& m) {
    for (std::size_t i = 0; i < kRebuildRegionCount; ++i)
        if (!std::isfinite(m.band_db[i]) || !std::isfinite(m.side_db[i])) return false;
    return std::isfinite(m.mud_index_db) && std::isfinite(m.harsh_index_db) &&
           std::isfinite(m.crest_db);
}

bool valid_layer(const RebuildLayer& l, std::string& why) {
    const std::string at = "layer \"" + l.name + "\" ";
    if (!good_text(l.name)) return refuse(why, "a layer name is empty, too long or has a control byte");
    if (!in(l.low_hz, 20, 20000) || !in(l.high_hz, 20, 20000) || !(l.low_hz < l.high_hz))
        return refuse(why, at + "band is outside 20 Hz-20 kHz or empty");
    if (!in(l.notch_hz, 20, 20000) || !in(l.notch_db, -12, 0) || !in(l.notch_q, 0.1, 10))
        return refuse(why, at + "notch is out of range");
    if (!in(l.drive_db, 0, 24)) return refuse(why, at + "drive is outside 0..24 dB");
    if (!in(l.send_db, -60, 6)) return refuse(why, at + "send is outside -60..+6 dB");
    if (!in(l.width_pct, 0, kMaxRebuildWidthPct)) return refuse(why, at + "width is outside 0..130 %");
    return true;
}

}  // namespace

const char* rebuild_region_name(RebuildRegion r) {
    return kRegions[static_cast<unsigned>(r)].name;
}
double rebuild_region_low_hz(RebuildRegion r) { return kRegions[static_cast<unsigned>(r)].low; }
double rebuild_region_high_hz(RebuildRegion r) { return kRegions[static_cast<unsigned>(r)].high; }
const char* rebuild_eq_kind_name(RebuildEqKind k) { return kEqKinds[static_cast<unsigned>(k)]; }
const char* rebuild_stop_name(RebuildStop s) { return kStops[static_cast<unsigned>(s)]; }

std::size_t rebuild_eq_insert_count(const std::vector<RebuildEqBand>& bands) {
    std::size_t per_kind[sizeof kEqKinds / sizeof *kEqKinds] = {};
    for (const RebuildEqBand& b : bands) ++per_kind[static_cast<unsigned>(b.kind)];
    std::size_t n = (per_kind[0] + kAsEqBellsPerInsert - 1) / kAsEqBellsPerInsert;
    for (std::size_t k = 1; k < sizeof per_kind / sizeof *per_kind; ++k)
        if (per_kind[k] > n) n = per_kind[k];
    return n;
}

bool validate_rebuild_proposal(const RebuildProposal& p, std::string& why) {
    if (!finite_measure(p.current) || !finite_measure(p.target) ||
        !finite_measure(p.predicted.measure))
        return refuse(why, "a measure has a number that is not finite");
    if (!validate_rebuild_curve(p.current.curve, false, "current", why) ||
        !validate_rebuild_curve(p.target.curve, false, "target", why) ||
        !validate_rebuild_curve(p.predicted.measure.curve, false, "predicted", why) ||
        !validate_rebuild_curve(p.match_gain, true, "match_gain", why))
        return false;
    const double ppo = p.target.curve.points_per_octave;
    if (p.current.curve.points_per_octave != ppo ||
        p.predicted.measure.curve.points_per_octave != ppo ||
        (!p.match_gain.db.empty() && p.match_gain.points_per_octave != ppo))
        return refuse(why, "the curves are not on one grid");
    if (!validate_rebuild_render(p.render, why)) return false;
    if (!in(p.tolerance_db, kMinRebuildToleranceDb, kMaxRebuildToleranceDb))
        return refuse(why, "tolerance_db is outside 0.25..6 dB");
    if (p.predicted.stop == RebuildStop::WithinTolerance) {
        std::string miss;
        if (!rebuild_within_tolerance(p, miss))
            return refuse(why, "stop is within_tolerance but the prediction misses: " + miss);
    }
    for (std::size_t i = 0; i < kRebuildRegionCount; ++i) {
        if (std::fabs(p.target.band_db[i] - p.current.band_db[i]) > kMaxRebuildTargetDb)
            return refuse(why, std::string("target ") + kRegions[i].name +
                                   " is more than 6 dB from the current level");
    }
    if (!in(p.predicted.loudness_delta_lu, -60, 60) ||
        !in(p.predicted.low_mono_correlation, -1, 1))
        return refuse(why, "the prediction is out of range");
    if (p.predicted.iterations < 1 || p.predicted.iterations > kMaxRebuildIterations)
        return refuse(why, "predicted iterations is outside 1..1000");
    if (p.corrective_eq.size() > kMaxRebuildEqBands) return refuse(why, "more than 40 EQ bands");
    for (const RebuildEqBand& b : p.corrective_eq) {
        if (!in(b.freq_hz, 20, 20000) || !in(b.gain_db, -12, 12) || !in(b.q, 0.1, kMaxRebuildEqQ))
            return refuse(why, "an EQ band is out of range");
    }
    if (rebuild_eq_insert_count(p.corrective_eq) > kMaxRebuildEqInserts)
        return refuse(why, "the EQ bands need more than 8 AS EQ inserts");
    if (p.layers.size() > kMaxRebuildLayers) return refuse(why, "more than 4 layers");
    for (std::size_t i = 0; i < p.layers.size(); ++i) {
        if (!valid_layer(p.layers[i], why)) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (p.layers[j].name == p.layers[i].name)
                return refuse(why, "two layers named \"" + p.layers[i].name + "\"");
    }
    if (p.notes.size() > kMaxRebuildNotes) return refuse(why, "more than 16 notes");
    for (const std::string& n : p.notes)
        if (!good_text(n)) return refuse(why, "a note is empty, too long or has a control byte");
    return true;
}

std::string encode_rebuild_proposal(const RebuildProposal& p) {
    std::string o = "{";
    key(o, "schema");
    json_lite::write_string(o, kGuitarRebuildSchema);
    o += ',';
    key(o, "current");
    measure(o, p.current);
    o += ',';
    key(o, "target");
    measure(o, p.target);
    o += ',';
    key(o, "corrective_eq");
    o += '[';
    for (std::size_t i = 0; i < p.corrective_eq.size(); ++i) {
        const RebuildEqBand& b = p.corrective_eq[i];
        o += i ? ",{" : "{";
        key(o, "kind");
        json_lite::write_string(o, rebuild_eq_kind_name(b.kind));
        o += ',';
        num(o, "freq_hz", b.freq_hz);
        o += ',';
        num(o, "gain_db", b.gain_db);
        o += ',';
        num(o, "q", b.q);
        o += '}';
    }
    o += "],";
    key(o, "layers");
    o += '[';
    for (std::size_t i = 0; i < p.layers.size(); ++i) {
        const RebuildLayer& l = p.layers[i];
        o += i ? ",{" : "{";
        key(o, "name");
        json_lite::write_string(o, l.name);
        o += ',';
        num(o, "low_hz", l.low_hz);
        o += ',';
        num(o, "high_hz", l.high_hz);
        o += ',';
        key(o, "notch");
        o += l.notch ? "true" : "false";
        o += ',';
        num(o, "notch_hz", l.notch_hz);
        o += ',';
        num(o, "notch_db", l.notch_db);
        o += ',';
        num(o, "notch_q", l.notch_q);
        o += ',';
        num(o, "drive_db", l.drive_db);
        o += ',';
        num(o, "send_db", l.send_db);
        o += ',';
        num(o, "width_pct", l.width_pct);
        o += '}';
    }
    o += "],";
    key(o, "match_gain");
    write_rebuild_curve(o, p.match_gain);
    o += ',';
    num(o, "tolerance_db", p.tolerance_db);
    o += ',';
    key(o, "render");
    write_rebuild_render(o, p.render);
    o += ',';
    key(o, "predicted");
    o += '{';
    key(o, "measure");
    measure(o, p.predicted.measure);
    o += ',';
    num(o, "loudness_delta_lu", p.predicted.loudness_delta_lu);
    o += ',';
    num(o, "low_mono_correlation", p.predicted.low_mono_correlation);
    o += ',';
    num(o, "iterations", p.predicted.iterations);
    o += ',';
    key(o, "stop");
    json_lite::write_string(o, rebuild_stop_name(p.predicted.stop));
    o += "},";
    key(o, "notes");
    o += '[';
    for (std::size_t i = 0; i < p.notes.size(); ++i) {
        if (i) o += ',';
        json_lite::write_string(o, p.notes[i]);
    }
    o += "]}";
    return o;
}

bool decode_rebuild_proposal(const std::string& json, RebuildProposal& out, std::string& why) {
    Value root;
    if (!json_lite::parse(json, root, why)) return false;
    Fields f(root, "proposal", why);
    if (!f.is_object() || !f.only({"schema", "current", "target", "corrective_eq", "layers",
                                   "match_gain", "tolerance_db", "render", "predicted", "notes"}))
        return false;
    const Value* schema = f.get("schema", Value::Type::String);
    if (!schema) return false;
    if (schema->text != kGuitarRebuildSchema) return f.fail("schema", "is not sonora.guitar_rebuild/2");
    RebuildProposal p;
    const Value* current = f.get("current", Value::Type::Object);
    const Value* target = f.get("target", Value::Type::Object);
    const Value* eq = f.get("corrective_eq", Value::Type::Array);
    const Value* layers = f.get("layers", Value::Type::Array);
    const Value* predicted = f.get("predicted", Value::Type::Object);
    const Value* notes = f.get("notes", Value::Type::Array);
    const Value* match = f.get("match_gain", Value::Type::Object);
    if (!current || !target || !eq || !layers || !predicted || !notes || !match) return false;
    const Value* render = f.get("render", Value::Type::Object);
    if (!f.number("tolerance_db", p.tolerance_db)) return false;
    if (!render || !read_rebuild_curve(*match, "match_gain", p.match_gain, why) ||
        !read_rebuild_render(*render, p.render, why))
        return false;
    if (!read_measure(*current, "current", p.current, why) ||
        !read_measure(*target, "target", p.target, why) ||
        !read_prediction(*predicted, p.predicted, why))
        return false;
    // Caps before reading, so a huge array costs nothing more than the parse.
    if (eq->items.size() > kMaxRebuildEqBands) return refuse(why, "more than 40 EQ bands");
    if (layers->items.size() > kMaxRebuildLayers) return refuse(why, "more than 4 layers");
    if (notes->items.size() > kMaxRebuildNotes) return refuse(why, "more than 16 notes");
    for (const Value& v : eq->items) {
        p.corrective_eq.emplace_back();
        if (!read_band(v, p.corrective_eq.back(), why)) return false;
    }
    for (const Value& v : layers->items) {
        p.layers.emplace_back();
        if (!read_layer(v, p.layers.back(), why)) return false;
    }
    for (const Value& v : notes->items) {
        if (v.type != Value::Type::String) return refuse(why, "notes[] is not a string");
        p.notes.push_back(v.text);
    }
    if (!validate_rebuild_proposal(p, why)) return false;
    out = std::move(p);
    return true;
}

}  // namespace sonora::api
