// SPDX-License-Identifier: GPL-3.0-or-later
//
// The report's parser and validator (schema v1, measure_report.h).
#include <algorithm>
#include <cmath>
#include <string>

#include "report_fields.h"
#include "sonora/analyze/measure/measure_report.h"

namespace sonora::analyze::measure {

using namespace detail;

namespace {

bool kind_from(const std::string& s, ReportKind& out) {
    if (s == "measure") { out = ReportKind::Measure; return true; }
    if (s == "compare") { out = ReportKind::Compare; return true; }
    if (s == "role_profile") { out = ReportKind::RoleProfile; return true; }
    return false;
}

bool priority_from(const std::string& s, PathPriority& out) {
    for (PathPriority p : {PathPriority::Essential, PathPriority::Medium,
                           PathPriority::Cosmetic, PathPriority::None}) {
        if (s == to_string(p)) { out = p; return true; }
    }
    return false;
}

bool read_header(const Value& doc, MeasureReport& r, std::string& error) {
    std::string s;
    if (!text(doc, "schema", "", s, error)) return false;
    if (s != kReportSchema) return fail(error, "schema: not a measure report");
    std::int64_t v = 0;
    if (!integer(doc, "version", "", 0, 1 << 20, v, error)) return false;
    if (v != kReportVersion) return fail(error, "version: unsupported");
    if (!text(doc, "kind", "", s, error)) return false;
    if (!kind_from(s, r.kind)) return fail(error, "kind: unknown");
    if (!text(doc, "source", "", r.source, error)) return false;
    if (r.kind == ReportKind::RoleProfile && !text(doc, "role", "", r.role, error)) return false;
    std::int64_t rate = 0;
    if (!integer(doc, "sample_rate", "", 8000, 768000, rate, error)) return false;
    r.sample_rate = static_cast<int>(rate);
    if (r.kind == ReportKind::Measure)
        return closed(doc, {"schema", "version", "kind", "source", "sample_rate", "sections",
                            "loudness", "stereo", "tolerances", "cut_here_rule", "bands"},
                      "", error);
    if (r.kind == ReportKind::Compare)
        return closed(doc, {"schema", "version", "kind", "source", "sample_rate", "sections",
                            "loudness", "stereo", "tolerances", "cut_here_rule", "bands",
                            "tone"},
                      "", error);
    return closed(doc, {"schema", "version", "kind", "source", "role", "sample_rate",
                        "sections", "loudness", "stereo", "tolerances", "cut_here_rule",
                        "bands", "tone", "role_targets", "paths"},
                  "", error);
}

bool read_sections(const Value& doc, MeasureReport& r, std::string& error) {
    const Value* arr = member(doc, "sections", Value::Type::Array, "", error);
    if (!arr) return false;
    if (arr->items().empty()) return fail(error, "sections: empty");
    for (std::size_t i = 0; i < arr->items().size(); ++i) {
        const Value& o = arr->items()[i];
        const std::string w = "sections[" + std::to_string(i) + "].";
        if (!o.is_object()) return fail(error, w + ": not an object");
        SectionRecord s;
        std::int64_t frames = 0;
        if (!closed(o, {"start_s", "end_s", "duration_s", "frames"}, w, error) ||
            !number(o, "start_s", w, 0, 1e7, s.start_s, error) ||
            !number(o, "end_s", w, 0, 1e7, s.end_s, error) ||
            !number(o, "duration_s", w, 0, 1e7, s.duration_s, error) ||
            !integer(o, "frames", w, 1, INT64_MAX, frames, error))
            return false;
        s.frames = frames;
        if (s.end_s <= s.start_s) return fail(error, w + "end_s: not after start_s");
        if (std::fabs(s.duration_s - (s.end_s - s.start_s)) > 1e-6)
            return fail(error, w + "duration_s: not end_s - start_s");
        const double expect = s.duration_s * r.sample_rate;
        if (std::fabs(static_cast<double>(frames) - expect) > 1.0)
            return fail(error, w + "frames: not duration_s x sample_rate");
        r.sections.push_back(s);
    }
    return true;
}

bool read_loudness(const Value& doc, Loudness& l, std::string& error) {
    const Value* o = member(doc, "loudness", Value::Type::Object, "", error);
    if (!o) return false;
    const std::string w = "loudness.";
    if (!closed(*o, {"integrated_lufs", "lra_lu", "true_peak_dbtp", "crest_db", "crest400_db",
                     "level_re_mix_lu"}, w, error) ||
        !number(*o, "integrated_lufs", w, -200, 30, l.integrated_lufs, error) ||
        !number(*o, "lra_lu", w, 0, 100, l.lra_lu, error) ||
        !number(*o, "true_peak_dbtp", w, -200, 30, l.true_peak_dbtp, error) ||
        !number(*o, "crest_db", w, 0, 100, l.crest_db, error) ||
        !number(*o, "crest400_db", w, 0, 100, l.crest400_db, error))
        return false;
    const Value* mix = o->find("level_re_mix_lu");
    if (!mix) return fail(error, w + "level_re_mix_lu: missing");
    l.has_level_re_mix = !mix->is_null();
    return !l.has_level_re_mix ||
           number(*o, "level_re_mix_lu", w, -100, 30, l.level_re_mix_lu, error);
}

bool read_stereo(const Value& doc, Stereo& s, std::string& error) {
    const Value* o = member(doc, "stereo", Value::Type::Object, "", error);
    if (!o) return false;
    const std::string w = "stereo.";
    if (!closed(*o, {"correlation", "side_mid_db", "bands"}, w, error) ||
        !number(*o, "correlation", w, -1, 1, s.correlation, error) ||
        !number(*o, "side_mid_db", w, -200, 200, s.side_mid_db, error))
        return false;
    const Value* arr = member(*o, "bands", Value::Type::Array, w, error);
    if (!arr) return false;
    if (arr->items().size() != kStereoBandCount) return fail(error, w + "bands: not 5 bands");
    for (std::size_t i = 0; i < kStereoBandCount; ++i) {
        const Value& b = arr->items()[i];
        const std::string wb = w + "bands[" + std::to_string(i) + "].";
        if (!b.is_object()) return fail(error, wb + ": not an object");
        StereoBand sb;
        if (!closed(b, {"name", "correlation", "side_mid_db"}, wb, error) ||
            !text(b, "name", wb, sb.name, error) ||
            !number(b, "correlation", wb, -1, 1, sb.correlation, error) ||
            !number(b, "side_mid_db", wb, -200, 200, sb.side_mid_db, error))
            return false;
        if (sb.name != kStereoBands[i].name) return fail(error, wb + "name: not the grid's band");
        s.bands.push_back(sb);
    }
    return true;
}

bool read_tolerances(const Value& doc, Tolerances& t, std::string& error) {
    const Value* o = member(doc, "tolerances", Value::Type::Object, "", error);
    if (!o) return false;
    const std::string w = "tolerances.";
    return closed(*o, {"lufs", "lra_lu", "crest_db", "crest400_db", "correlation", "band_db", "tone_band_db",
                       "side_mid_db", "level_re_mix_lu"}, w, error) &&
           number(*o, "lufs", w, 0, 60, t.lufs, error) &&
           number(*o, "lra_lu", w, 0, 60, t.lra_lu, error) &&
           number(*o, "crest_db", w, 0, 60, t.crest_db, error) &&
           number(*o, "crest400_db", w, 0, 60, t.crest400_db, error) &&
           number(*o, "correlation", w, 0, 2, t.correlation, error) &&
           number(*o, "band_db", w, 0, 60, t.band_db, error) &&
           number(*o, "tone_band_db", w, 0, 60, t.tone_band_db, error) &&
           number(*o, "side_mid_db", w, 0, 60, t.side_mid_db, error) &&
           number(*o, "level_re_mix_lu", w, 0, 60, t.level_re_mix_lu, error);
}

bool read_band(const Value& v, std::size_t i, const CutHereRule& rule, Band& b,
               std::string& error) {
    const std::string w = "bands[" + std::to_string(i) + "].";
    if (!v.is_object()) return fail(error, w + ": not an object");
    if (!closed(v, {"center_hz", "level_db", "target_db", "gain_db", "cut_here"}, w, error) ||
        !number(v, "center_hz", w, 10, 30000, b.center_hz, error) ||
        !number(v, "level_db", w, -300, 200, b.level_db, error) ||
        !number(v, "target_db", w, -200, 200, b.target_db, error) ||
        !number(v, "gain_db", w, -60, 60, b.gain_db, error))
        return false;
    if (!on_grid(static_cast<int>(i), b.center_hz))
        return fail(error, w + "center_hz: off the 1/6-octave grid");
    const Value* cut = member(v, "cut_here", Value::Type::Bool, w, error);
    if (!cut) return false;
    b.cut_here = cut->as_bool();
    const bool empty = b.level_db < rule.reference_db - rule.below_strongest_db;
    if (b.cut_here != empty) return fail(error, w + "cut_here: disagrees with cut_here_rule");
    if (b.cut_here && b.gain_db > 0.0)
        return fail(error, w + "gain_db: boost in a cut_here band");
    return true;
}

bool read_bands(const Value& doc, MeasureReport& r, std::string& error) {
    const Value* o = member(doc, "cut_here_rule", Value::Type::Object, "", error);
    if (!o) return false;
    const std::string w = "cut_here_rule.";
    if (!closed(*o, {"below_strongest_db", "reference_db"}, w, error) ||
        !number(*o, "below_strongest_db", w, 1, 200, r.cut_here_rule.below_strongest_db, error) ||
        !number(*o, "reference_db", w, -300, 200, r.cut_here_rule.reference_db, error))
        return false;
    const Value* arr = member(doc, "bands", Value::Type::Array, "", error);
    if (!arr) return false;
    if (arr->items().size() != static_cast<std::size_t>(kGridBands))
        return fail(error, "bands: not the 58-band grid");
    double strongest = -1e300;
    for (std::size_t i = 0; i < arr->items().size(); ++i) {
        Band b;
        if (!read_band(arr->items()[i], i, r.cut_here_rule, b, error)) return false;
        strongest = std::max(strongest, b.level_db);
        r.bands.push_back(b);
    }
    if (std::fabs(strongest - r.cut_here_rule.reference_db) > 1e-6)
        return fail(error, "cut_here_rule.reference_db: not the strongest band");
    return true;
}

bool read_tone(const Value& doc, MeasureReport& r, std::string& error) {
    if (r.kind == ReportKind::Measure) return true;
    const Value* arr = member(doc, "tone", Value::Type::Array, "", error);
    if (!arr) return false;
    if (arr->items().size() != kToneBandCount) return fail(error, "tone: not 6 bands");
    for (std::size_t i = 0; i < kToneBandCount; ++i) {
        const Value& b = arr->items()[i];
        const std::string w = "tone[" + std::to_string(i) + "].";
        if (!b.is_object()) return fail(error, w + ": not an object");
        ToneBand t;
        if (!closed(b, {"name", "delta_db", "target_db", "cut_here"}, w, error) ||
            !text(b, "name", w, t.name, error) ||
            !number(b, "delta_db", w, -200, 200, t.delta_db, error) ||
            !number(b, "target_db", w, -200, 200, t.target_db, error))
            return false;
        if (t.name != kToneBands[i].name) return fail(error, w + "name: not the grid's band");
        const Value* cut = member(b, "cut_here", Value::Type::Bool, w, error);
        if (!cut) return false;
        t.cut_here = cut->as_bool();
        if (t.cut_here && (t.delta_db > 0.0 || t.target_db > 0.0))
            return fail(error, w + "target_db: boost in a cut_here band");
        r.tone.push_back(t);
    }
    return true;
}

bool read_scalar(const Value& o, const char* key, double lo, double hi, ScalarTarget& t,
                 std::string& error) {
    const std::string w = std::string("role_targets.") + key;
    const Value* v = member(o, key, Value::Type::Object, "role_targets.", error);
    if (!v) return false;
    const std::string wd = w + ".";
    return closed(*v, {"raw", "finished", "target"}, wd, error) &&
           number(*v, "raw", wd, lo, hi, t.raw, error) &&
           number(*v, "finished", wd, lo, hi, t.finished, error) &&
           number(*v, "target", wd, lo, hi, t.target, error);
}

bool read_role(const Value& doc, MeasureReport& r, std::string& error) {
    if (r.kind != ReportKind::RoleProfile) return true;
    const Value* o = member(doc, "role_targets", Value::Type::Object, "", error);
    if (!o) return false;
    RoleTargets& t = r.role_targets;
    if (!closed(*o, {"level_re_mix_lu", "crest400_db", "lra_lu", "correlation"},
                "role_targets.", error) ||
        !read_scalar(*o, "level_re_mix_lu", -100, 30, t.level_re_mix_lu, error) ||
        !read_scalar(*o, "crest400_db", 0, 100, t.crest400_db, error) ||
        !read_scalar(*o, "lra_lu", 0, 100, t.lra_lu, error) ||
        !read_scalar(*o, "correlation", -1, 1, t.correlation, error))
        return false;
    const Value* arr = member(doc, "paths", Value::Type::Array, "", error);
    if (!arr) return false;
    for (std::size_t i = 0; i < arr->items().size(); ++i) {
        const Value& p = arr->items()[i];
        const std::string w = "paths[" + std::to_string(i) + "].";
        if (!p.is_object()) return fail(error, w + ": not an object");
        PathContribution c;
        std::string prio;
        if (!closed(p, {"name", "stem_drop_lu", "level_re_stem_db", "priority", "estimated"},
                    w, error) ||
            !text(p, "name", w, c.name, error) ||
            !number(p, "stem_drop_lu", w, -60, 60, c.stem_drop_lu, error) ||
            !number(p, "level_re_stem_db", w, -120, 60, c.level_re_stem_db, error) ||
            !text(p, "priority", w, prio, error))
            return false;
        if (!priority_from(prio, c.priority)) return fail(error, w + "priority: unknown");
        const Value* est = member(p, "estimated", Value::Type::Bool, w, error);
        if (!est) return false;
        c.estimated = est->as_bool();
        r.paths.push_back(c);
    }
    return true;
}

bool read_all(const Value& doc, MeasureReport& r, std::string& error) {
    if (!doc.is_object()) return fail(error, "report: not an object");
    return read_header(doc, r, error) && read_sections(doc, r, error) &&
           read_loudness(doc, r.loudness, error) && read_stereo(doc, r.stereo, error) &&
           read_tolerances(doc, r.tolerances, error) && read_bands(doc, r, error) &&
           read_tone(doc, r, error) && read_role(doc, r, error);
}

}  // namespace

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

bool read_report(const std::string& text_in, MeasureReport& out, std::string& error) {
    Value doc;
    json::Error perr;
    if (!json::parse(text_in, doc, perr)) {
        error = "json: " + perr.message + " at line " + std::to_string(perr.line);
        return false;
    }
    return from_json(doc, out, error);
}

}  // namespace sonora::analyze::measure
