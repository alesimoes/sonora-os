// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two reports `sonora-analyze vocalglue` writes (ADR-0312 §5, ADR-0313
// §5). Seat: features before and after, the proposal with its residuals,
// the search's counts. Harmony: the key used, the spec, and one written
// file per voice. Settings and file names, never audio. Strict JSON, every
// key required. Offline only; allocates.
//
//   sonora-analyze vocalglue seat --session S --track T
//                  [--ref r.wav --region A:B] [--out r.json]
//   sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav
//                  --spec h.json --out-dir D
//
// Exit codes (ADR-0046): 0 written (red verdicts included), 1 failed,
// 2 usage, 130 cancelled.
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/analyze/harmony_spec.h"
#include "sonora/analyze/vocal_glue_proposal.h"
#include "sonora/analyze/vocal_seat_features.h"

namespace sonora::analyze {

constexpr int kVocalGlueReportSchema = 1;

struct SeatReport {
    std::string track_id;
    std::string reference;  // file name echoed verbatim, never parsed; empty = none
    double region_start_s = 0.0;
    double region_end_s = 0.0;
    int evaluations = 0;
    int budget = 0;
    bool stopped_at_budget = false;
    VocalSeatFeatures before;
    VocalSeatFeatures after;
    VocalGlueProposal proposal;
};

struct HarmonyVoiceFile {
    std::string file;  // name inside --out-dir; a new file, never the lead
    int degree_offset = 0;
};

struct HarmonyReport {
    HarmonySpec spec;  // as rendered (key included)
    std::vector<HarmonyVoiceFile> files;  // one per voice, in spec order
    int out_of_scale_notes = 0;
};

namespace vg_report_detail {

inline bool count(const json::Value& root, const char* key, int& out, const char* doc, std::string& error) {
    std::int64_t v = 0;
    if (!tonematch_json::read_int(root, key, v, doc, error)) return false;
    if (v < 0 || v > 1000000000) {
        error = std::string(doc) + ": '" + key + "' out of range";
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

inline bool header(const json::Value& root, const char* pass, const char* doc, std::string& error) {
    namespace tj = tonematch_json;
    std::int64_t schema = 0;
    std::string p;
    if (!tj::read_int(root, "schema", schema, doc, error) || !tj::read_string(root, "pass", p, doc, error))
        return false;
    if (schema != kVocalGlueReportSchema || p != pass) {
        error = std::string(doc) + ": not a " + pass + " report of schema " + std::to_string(kVocalGlueReportSchema);
        return false;
    }
    return true;
}

}  // namespace vg_report_detail

inline bool seat_report_to_json(const SeatReport& r, std::string& out, std::string& error) {
    using json::Value;
    using tonematch_json::num;
    if (r.track_id.empty() || !(r.region_end_s > r.region_start_s) || r.region_start_s < 0.0 || r.evaluations < 0 ||
        r.budget < 0 || !vocal_glue_proposal_valid(r.proposal, error)) {
        if (error.empty()) error = "seat report: no track, bad region or counts";
        error += "; not written";
        return false;
    }
    Value root = Value::object();
    root.set("pass", Value::string("vocalglue.seat"));
    root.set("schema", Value::integer(kVocalGlueReportSchema));
    root.set("track_id", Value::string(r.track_id));
    root.set("reference", Value::string(r.reference));
    root.set("region_start_s", num(r.region_start_s));
    root.set("region_end_s", num(r.region_end_s));
    root.set("evaluations", Value::integer(r.evaluations));
    root.set("budget", Value::integer(r.budget));
    root.set("stopped_at_budget", Value::boolean(r.stopped_at_budget));
    root.set("before", seat_features_json(r.before));
    root.set("after", seat_features_json(r.after));
    root.set("proposal", vocal_glue_proposal_json(r.proposal));
    return json::write(root, out, error);
}

inline bool parse_seat_report(std::string_view text, SeatReport& out, std::string& error) {
    namespace tj = tonematch_json;
    using namespace vg_report_detail;
    const char* doc = "seat report";
    json::Value root;
    if (!tj::parse_root(text, root, doc, error)) return false;
    static const auto keys = {"pass",        "schema", "track_id",          "reference", "region_start_s",
                              "region_end_s", "evaluations", "budget", "stopped_at_budget", "before",
                              "after",       "proposal"};
    SeatReport r;
    if (!tj::keys_ok(root, keys, keys, doc, error) || !header(root, "vocalglue.seat", doc, error) ||
        !tj::read_string(root, "track_id", r.track_id, doc, error) ||
        !tj::read_string(root, "reference", r.reference, doc, error) ||
        !tj::read_double(root, "region_start_s", r.region_start_s, doc, error) ||
        !tj::read_double(root, "region_end_s", r.region_end_s, doc, error) ||
        !count(root, "evaluations", r.evaluations, doc, error) || !count(root, "budget", r.budget, doc, error) ||
        !tj::read_bool(root, "stopped_at_budget", r.stopped_at_budget, doc, error))
        return false;
    if (r.track_id.empty() || !(r.region_end_s > r.region_start_s) || r.region_start_s < 0.0) {
        error = "seat report: no track or region end not after its start";
        return false;
    }
    if (!parse_seat_features(*root.find("before"), r.before, error) ||
        !parse_seat_features(*root.find("after"), r.after, error) ||
        !parse_vocal_glue_proposal(*root.find("proposal"), r.proposal, error))
        return false;
    out = std::move(r);
    return true;
}

// A voice file is a plain name: no directory part, so the report can only
// point inside --out-dir.
inline bool voice_file_name_ok(const std::string& f) {
    return !f.empty() && f != "." && f != ".." && f.find('/') == std::string::npos &&
           f.find('\\') == std::string::npos;
}

inline bool harmony_report_to_json(const HarmonyReport& r, std::string& out, std::string& error) {
    using json::Value;
    if (!harmony_spec_valid(r.spec, error)) return false;
    if (r.files.size() != r.spec.voices.size() || r.out_of_scale_notes < 0) {
        error = "harmony report: one file per voice; not written";
        return false;
    }
    Value files = Value::array();
    for (std::size_t i = 0; i < r.files.size(); ++i) {
        if (!voice_file_name_ok(r.files[i].file) || r.files[i].degree_offset != r.spec.voices[i].degree_offset) {
            error = "harmony report: voice file " + std::to_string(i + 1) + " is not a plain name of its voice";
            return false;
        }
        Value o = Value::object();
        o.set("file", Value::string(r.files[i].file));
        o.set("degree_offset", Value::integer(r.files[i].degree_offset));
        files.push(std::move(o));
    }
    Value root = Value::object();
    root.set("pass", Value::string("vocalglue.harmony"));
    root.set("schema", Value::integer(kVocalGlueReportSchema));
    root.set("spec", harmony_spec_json(r.spec));
    root.set("files", std::move(files));
    root.set("out_of_scale_notes", Value::integer(r.out_of_scale_notes));
    return json::write(root, out, error);
}

inline bool parse_harmony_report(std::string_view text, HarmonyReport& out, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "harmony report";
    json::Value root;
    if (!tj::parse_root(text, root, doc, error)) return false;
    static const auto keys = {"pass", "schema", "spec", "files", "out_of_scale_notes"};
    HarmonyReport r;
    if (!tj::keys_ok(root, keys, keys, doc, error) || !vg_report_detail::header(root, "vocalglue.harmony", doc, error) ||
        !vg_report_detail::count(root, "out_of_scale_notes", r.out_of_scale_notes, doc, error) ||
        !parse_harmony_spec(*root.find("spec"), r.spec, error))
        return false;
    const json::Value* files = root.find("files");
    if (!files->is_array()) {
        error = "harmony report: 'files' is not an array";
        return false;
    }
    for (const auto& o : files->items()) {
        HarmonyVoiceFile f;
        std::int64_t deg = 0;
        if (!tj::keys_ok(o, {"file", "degree_offset"}, {"file", "degree_offset"}, doc, error) ||
            !tj::read_string(o, "file", f.file, doc, error) || !tj::read_int(o, "degree_offset", deg, doc, error))
            return false;
        if (deg < -kMaxDegreeOffset || deg > kMaxDegreeOffset) {
            error = "harmony report: degree_offset out of range";
            return false;
        }
        f.degree_offset = static_cast<int>(deg);
        r.files.push_back(std::move(f));
    }
    if (r.files.size() != r.spec.voices.size()) {
        error = "harmony report: one file per voice";
        return false;
    }
    for (std::size_t i = 0; i < r.files.size(); ++i)
        if (!voice_file_name_ok(r.files[i].file) || r.files[i].degree_offset != r.spec.voices[i].degree_offset) {
            error = "harmony report: voice file " + std::to_string(i + 1) + " is not a plain name of its voice";
            return false;
        }
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze
