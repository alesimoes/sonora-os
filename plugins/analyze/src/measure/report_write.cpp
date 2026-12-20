// SPDX-License-Identifier: GPL-3.0-or-later
//
// The report's writer and the producer-side helpers (schema v1).
#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>

#include "sonora/analyze/measure/measure_report.h"

namespace sonora::analyze::measure {

using json::Value;

namespace {

// Doubles, shortest round-trip form: a reader gets back the exact value, so
// a report survives write -> read -> write byte for byte. A non-finite value
// is written as a non-number lexeme the validator then refuses.
Value num(double d) {
    if (!std::isfinite(d)) return Value::string("non-finite");
    char buf[32];
    const auto res = std::to_chars(buf, buf + sizeof(buf), d);
    return Value::number_lexeme(std::string(buf, res.ptr));
}

Value scalar(const ScalarTarget& t) {
    Value o = Value::object();
    o.set("raw", num(t.raw));
    o.set("finished", num(t.finished));
    o.set("target", num(t.target));
    return o;
}

Value sections_json(const MeasureReport& r) {
    Value arr = Value::array();
    for (const SectionRecord& s : r.sections) {
        Value o = Value::object();
        o.set("start_s", num(s.start_s));
        o.set("end_s", num(s.end_s));
        o.set("duration_s", num(s.duration_s));
        o.set("frames", Value::integer(s.frames));
        arr.push(std::move(o));
    }
    return arr;
}

Value loudness_json(const Loudness& l) {
    Value o = Value::object();
    o.set("integrated_lufs", num(l.integrated_lufs));
    o.set("lra_lu", num(l.lra_lu));
    o.set("true_peak_dbtp", num(l.true_peak_dbtp));
    o.set("crest_db", num(l.crest_db));
    o.set("crest400_db", num(l.crest400_db));
    o.set("level_re_mix_lu", l.has_level_re_mix ? num(l.level_re_mix_lu) : Value::null());
    return o;
}

Value stereo_json(const Stereo& s) {
    Value o = Value::object();
    o.set("correlation", num(s.correlation));
    o.set("side_mid_db", num(s.side_mid_db));
    Value bands = Value::array();
    for (const StereoBand& b : s.bands) {
        Value e = Value::object();
        e.set("name", Value::string(b.name));
        e.set("correlation", num(b.correlation));
        e.set("side_mid_db", num(b.side_mid_db));
        bands.push(std::move(e));
    }
    o.set("bands", std::move(bands));
    return o;
}

Value tolerances_json(const Tolerances& t) {
    Value o = Value::object();
    o.set("lufs", num(t.lufs));
    o.set("lra_lu", num(t.lra_lu));
    o.set("crest_db", num(t.crest_db));
    o.set("crest400_db", num(t.crest400_db));
    o.set("correlation", num(t.correlation));
    o.set("band_db", num(t.band_db));
    o.set("tone_band_db", num(t.tone_band_db));
    o.set("side_mid_db", num(t.side_mid_db));
    o.set("level_re_mix_lu", num(t.level_re_mix_lu));
    return o;
}

Value bands_json(const MeasureReport& r) {
    Value arr = Value::array();
    for (const Band& b : r.bands) {
        Value o = Value::object();
        o.set("center_hz", num(b.center_hz));
        o.set("level_db", num(b.level_db));
        o.set("target_db", num(b.target_db));
        o.set("gain_db", num(b.gain_db));
        o.set("cut_here", Value::boolean(b.cut_here));
        arr.push(std::move(o));
    }
    return arr;
}

Value tone_json(const MeasureReport& r) {
    Value arr = Value::array();
    for (const ToneBand& t : r.tone) {
        Value o = Value::object();
        o.set("name", Value::string(t.name));
        o.set("delta_db", num(t.delta_db));
        o.set("target_db", num(t.target_db));
        o.set("cut_here", Value::boolean(t.cut_here));
        arr.push(std::move(o));
    }
    return arr;
}

Value role_targets_json(const RoleTargets& t) {
    Value o = Value::object();
    o.set("level_re_mix_lu", scalar(t.level_re_mix_lu));
    o.set("crest400_db", scalar(t.crest400_db));
    o.set("lra_lu", scalar(t.lra_lu));
    o.set("correlation", scalar(t.correlation));
    return o;
}

Value paths_json(const MeasureReport& r) {
    Value arr = Value::array();
    for (const PathContribution& p : r.paths) {
        Value o = Value::object();
        o.set("name", Value::string(p.name));
        o.set("stem_drop_lu", num(p.stem_drop_lu));
        o.set("level_re_stem_db", num(p.level_re_stem_db));
        o.set("priority", Value::string(to_string(p.priority)));
        o.set("estimated", Value::boolean(p.estimated));
        arr.push(std::move(o));
    }
    return arr;
}

}  // namespace

const char* to_string(ReportKind kind) {
    switch (kind) {
    case ReportKind::Measure: return "measure";
    case ReportKind::Compare: return "compare";
    case ReportKind::RoleProfile: return "role_profile";
    }
    return "measure";
}

const char* to_string(PathPriority p) {
    switch (p) {
    case PathPriority::Essential: return "essential";
    case PathPriority::Medium: return "medium";
    case PathPriority::Cosmetic: return "cosmetic";
    case PathPriority::None: return "none";
    }
    return "none";
}

bool record_section(const Section& s, int sample_rate, double length_s, SectionRecord& out,
                    std::string& error) {
    if (!(s.start_s >= 0.0)) {
        error = "section: negative start";
        return false;
    }
    if (!(s.end_s > s.start_s)) {
        error = "section: end not after start";
        return false;
    }
    if (s.end_s > length_s) {
        error = "section: past the end of the source";
        return false;
    }
    out.start_s = s.start_s;
    out.end_s = s.end_s;
    out.duration_s = s.end_s - s.start_s;
    out.frames = std::llround(out.duration_s * sample_rate);
    return true;
}

void apply_cut_here_rule(MeasureReport& r) {
    double strongest = -1e300;
    for (const Band& b : r.bands) strongest = std::max(strongest, b.level_db);
    r.cut_here_rule.reference_db = r.bands.empty() ? 0.0 : strongest;
    for (Band& b : r.bands)
        b.cut_here = b.level_db < strongest - r.cut_here_rule.below_strongest_db;
}

Value to_json(const MeasureReport& r) {
    Value doc = Value::object();
    doc.set("schema", Value::string(kReportSchema));
    doc.set("version", Value::integer(r.version));
    doc.set("kind", Value::string(to_string(r.kind)));
    doc.set("source", Value::string(r.source));
    if (r.kind == ReportKind::RoleProfile) doc.set("role", Value::string(r.role));
    doc.set("sample_rate", Value::integer(r.sample_rate));
    doc.set("sections", sections_json(r));
    doc.set("loudness", loudness_json(r.loudness));
    doc.set("stereo", stereo_json(r.stereo));
    doc.set("tolerances", tolerances_json(r.tolerances));
    Value rule = Value::object();
    rule.set("below_strongest_db", num(r.cut_here_rule.below_strongest_db));
    rule.set("reference_db", num(r.cut_here_rule.reference_db));
    doc.set("cut_here_rule", std::move(rule));
    doc.set("bands", bands_json(r));
    if (r.kind != ReportKind::Measure) doc.set("tone", tone_json(r));
    if (r.kind == ReportKind::RoleProfile) {
        doc.set("role_targets", role_targets_json(r.role_targets));
        doc.set("paths", paths_json(r));
    }
    return doc;
}

bool write_report(const MeasureReport& report, std::string& out, std::string& error) {
    const Value doc = to_json(report);
    if (!validate(doc, error)) return false;
    return json::write(doc, out, error);
}

}  // namespace sonora::analyze::measure
