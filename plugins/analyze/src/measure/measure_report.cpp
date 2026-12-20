// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/measure/measure_report.h"

#include <cmath>
#include <cstdint>

namespace sonora::analyze::measure {

namespace {

using json::Value;

constexpr double kSixthOctave = 1.122462048309373;  // 2^(1/6)

bool fail(std::string& error, const std::string& what) {
    error = what;
    return false;
}

const Value* member(const Value& obj, const char* key, Value::Type type,
                    const std::string& where, std::string& error) {
    const Value* v = obj.find(key);
    if (!v) {
        error = where + key + ": missing";
        return nullptr;
    }
    if (v->type() != type) {
        error = where + key + ": wrong type";
        return nullptr;
    }
    return v;
}

bool number(const Value& obj, const char* key, const std::string& where,
            double lo, double hi, double& out, std::string& error) {
    const Value* v = member(obj, key, Value::Type::Number, where, error);
    if (!v) return false;
    if (!v->to_double(out) || !std::isfinite(out))
        return fail(error, where + key + ": not a finite number");
    if (out < lo || out > hi) return fail(error, where + key + ": out of range");
    return true;
}

bool kind_from(const std::string& s, ReportKind& out) {
    if (s == "measure") { out = ReportKind::Measure; return true; }
    if (s == "compare") { out = ReportKind::Compare; return true; }
    if (s == "role_profile") { out = ReportKind::RoleProfile; return true; }
    return false;
}

bool check_header(const Value& doc, std::string& error) {
    const Value* schema = member(doc, "schema", Value::Type::String, "", error);
    if (!schema) return false;
    if (schema->text() != kReportSchema) return fail(error, "schema: not a measure report");
    const Value* ver = member(doc, "version", Value::Type::Number, "", error);
    if (!ver) return false;
    std::int64_t v = 0;
    if (!ver->to_int64(v) || v != kReportVersion)
        return fail(error, "version: unsupported");
    const Value* kind = member(doc, "kind", Value::Type::String, "", error);
    if (!kind) return false;
    ReportKind k;
    if (!kind_from(kind->text(), k)) return fail(error, "kind: unknown");
    const Value* src = member(doc, "source", Value::Type::String, "", error);
    if (!src) return false;
    if (src->text().empty()) return fail(error, "source: empty");
    const Value* sr = member(doc, "sample_rate", Value::Type::Number, "", error);
    if (!sr) return false;
    std::int64_t rate = 0;
    if (!sr->to_int64(rate) || rate < 8000 || rate > 768000)
        return fail(error, "sample_rate: out of range");
    return true;
}

bool read_loudness(const Value& doc, Loudness& l, std::string& error) {
    const Value* o = member(doc, "loudness", Value::Type::Object, "", error);
    if (!o) return false;
    const std::string w = "loudness.";
    return number(*o, "integrated_lufs", w, -200, 30, l.integrated_lufs, error) &&
           number(*o, "lra_lu", w, 0, 100, l.lra_lu, error) &&
           number(*o, "true_peak_dbtp", w, -200, 30, l.true_peak_dbtp, error) &&
           number(*o, "crest_db", w, 0, 100, l.crest_db, error);
}

bool read_stereo(const Value& doc, Stereo& s, std::string& error) {
    const Value* o = member(doc, "stereo", Value::Type::Object, "", error);
    if (!o) return false;
    const std::string w = "stereo.";
    return number(*o, "correlation", w, -1, 1, s.correlation, error) &&
           number(*o, "mid_side_db", w, -200, 200, s.mid_side_db, error);
}

bool read_tolerances(const Value& doc, Tolerances& t, std::string& error) {
    const Value* o = member(doc, "tolerances", Value::Type::Object, "", error);
    if (!o) return false;
    const std::string w = "tolerances.";
    return number(*o, "lufs", w, 0, 60, t.lufs, error) &&
           number(*o, "lra_lu", w, 0, 60, t.lra_lu, error) &&
           number(*o, "crest_db", w, 0, 60, t.crest_db, error) &&
           number(*o, "correlation", w, 0, 2, t.correlation, error) &&
           number(*o, "band_db", w, 0, 60, t.band_db, error);
}

bool read_band(const Value& v, std::size_t i, Band& b, std::string& error) {
    const std::string w = "bands[" + std::to_string(i) + "].";
    if (!v.is_object()) return fail(error, w + ": not an object");
    if (!number(v, "center_hz", w, 10, 30000, b.center_hz, error) ||
        !number(v, "level_db", w, -200, 200, b.level_db, error) ||
        !number(v, "target_db", w, -200, 200, b.target_db, error) ||
        !number(v, "gain_db", w, -60, 60, b.gain_db, error))
        return false;
    const Value* cut = member(v, "cut_here", Value::Type::Bool, w, error);
    if (!cut) return false;
    b.cut_here = cut->as_bool();
    if (b.cut_here && b.gain_db > 0.0)
        return fail(error, w + "gain_db: boost in a cut-only band");
    return true;
}

bool read_bands(const Value& doc, std::vector<Band>& bands, std::string& error) {
    const Value* arr = member(doc, "bands", Value::Type::Array, "", error);
    if (!arr) return false;
    if (arr->items().empty()) return fail(error, "bands: empty");
    bands.clear();
    for (std::size_t i = 0; i < arr->items().size(); ++i) {
        Band b;
        if (!read_band(arr->items()[i], i, b, error)) return false;
        if (!bands.empty()) {
            const double ratio = b.center_hz / bands.back().center_hz;
            if (std::fabs(ratio / kSixthOctave - 1.0) > 0.01)
                return fail(error, "bands[" + std::to_string(i) +
                                       "].center_hz: not 1/6 octave above the previous");
        }
        bands.push_back(b);
    }
    return true;
}

bool read_all(const Value& doc, MeasureReport& r, std::string& error) {
    if (!doc.is_object()) return fail(error, "report: not an object");
    if (!check_header(doc, error)) return false;
    kind_from(doc.find("kind")->text(), r.kind);
    r.version = kReportVersion;
    r.source = doc.find("source")->text();
    std::int64_t rate = 0;
    doc.find("sample_rate")->to_int64(rate);
    r.sample_rate = static_cast<int>(rate);
    return read_loudness(doc, r.loudness, error) && read_stereo(doc, r.stereo, error) &&
           read_tolerances(doc, r.tolerances, error) && read_bands(doc, r.bands, error);
}

Value num(double d) { return Value::number_float(static_cast<float>(d)); }

}  // namespace

const char* to_string(ReportKind kind) {
    switch (kind) {
    case ReportKind::Measure: return "measure";
    case ReportKind::Compare: return "compare";
    case ReportKind::RoleProfile: return "role_profile";
    }
    return "measure";
}

bool validate(const Value& doc, std::string& error) {
    MeasureReport scratch;
    return read_all(doc, scratch, error);
}

bool from_json(const Value& doc, MeasureReport& out, std::string& error) {
    MeasureReport r;
    if (!read_all(doc, r, error)) return false;
    out = std::move(r);
    return true;
}

Value to_json(const MeasureReport& r) {
    Value doc = Value::object();
    doc.set("schema", Value::string(kReportSchema));
    doc.set("version", Value::integer(r.version));
    doc.set("kind", Value::string(to_string(r.kind)));
    doc.set("source", Value::string(r.source));
    doc.set("sample_rate", Value::integer(r.sample_rate));
    Value l = Value::object();
    l.set("integrated_lufs", num(r.loudness.integrated_lufs));
    l.set("lra_lu", num(r.loudness.lra_lu));
    l.set("true_peak_dbtp", num(r.loudness.true_peak_dbtp));
    l.set("crest_db", num(r.loudness.crest_db));
    doc.set("loudness", std::move(l));
    Value s = Value::object();
    s.set("correlation", num(r.stereo.correlation));
    s.set("mid_side_db", num(r.stereo.mid_side_db));
    doc.set("stereo", std::move(s));
    Value t = Value::object();
    t.set("lufs", num(r.tolerances.lufs));
    t.set("lra_lu", num(r.tolerances.lra_lu));
    t.set("crest_db", num(r.tolerances.crest_db));
    t.set("correlation", num(r.tolerances.correlation));
    t.set("band_db", num(r.tolerances.band_db));
    doc.set("tolerances", std::move(t));
    Value bands = Value::array();
    for (const Band& b : r.bands) {
        Value o = Value::object();
        o.set("center_hz", num(b.center_hz));
        o.set("level_db", num(b.level_db));
        o.set("target_db", num(b.target_db));
        o.set("gain_db", num(b.gain_db));
        o.set("cut_here", Value::boolean(b.cut_here));
        bands.push(std::move(o));
    }
    doc.set("bands", std::move(bands));
    return doc;
}

bool write_report(const MeasureReport& report, std::string& out, std::string& error) {
    const Value doc = to_json(report);
    // A struct that breaks the schema is never written: what goes out is
    // what any reader accepts.
    if (!validate(doc, error)) return false;
    return json::write(doc, out, error);
}

bool read_report(const std::string& text, MeasureReport& out, std::string& error) {
    Value doc;
    json::Error perr;
    if (!json::parse(text, doc, perr)) {
        error = "json: " + perr.message + " at line " + std::to_string(perr.line);
        return false;
    }
    return from_json(doc, out, error);
}

}  // namespace sonora::analyze::measure
