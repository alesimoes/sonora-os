// SPDX-License-Identifier: GPL-3.0-or-later
#include <cctype>
#include <cstdio>
#include <filesystem>

#include "sonora/analyze/tonematch_json.h"
#include "sonora/ui_vocal_glue/vocal_glue_job.h"

namespace sonora::ui_vocal_glue {

namespace fs = std::filesystem;

std::vector<std::string> job_args(const JobRequest& r, const std::string& spec_path,
                                  const std::string& report_path) {
    using Kind = JobRequest::Kind;
    if (r.kind == Kind::DetectKey)
        return {"vocalglue", "harmony", "--vocal", r.vocal_path, "--mix", r.mix_path, "--detect-key", "--out", report_path};
    if (r.kind == Kind::Harmony)
        return {"vocalglue", "harmony", "--vocal", r.vocal_path, "--mix", r.mix_path, "--spec", spec_path,
                "--out-dir", r.out_dir, "--out", report_path};
    std::vector<std::string> a = {"vocalglue", "seat", "--session", r.session_path, "--track", r.track_id};
    if (!r.reference_path.empty()) {
        char region[64];
        std::snprintf(region, sizeof region, "%.3f:%.3f", r.region_start_s, r.region_end_s);
        a.insert(a.end(), {"--ref", r.reference_path, "--region", region});
        if (r.isolate) a.insert(a.end(), {"--isolate", "hpss"});
    }
    a.insert(a.end(), {"--out", report_path});
    return a;
}

bool parse_harmony_progress(const std::string& line, double& fraction) {
    const std::string key = "harmony ";
    const std::size_t at = line.find(key);
    if (at == std::string::npos) return false;
    int pct = 0;
    if (std::sscanf(line.c_str() + at + key.size(), "%d%%", &pct) != 1) return false;
    if (pct < 0 || pct > 100) return false;
    fraction = pct / 100.0;
    return true;
}

bool parse_seat_progress(const std::string& line, int& evaluation, int& budget) {
    const std::string key = "evaluation ";
    const std::size_t at = line.find(key);
    if (at == std::string::npos) return false;
    int e = 0, b = 0;
    if (std::sscanf(line.c_str() + at + key.size(), "%d of %d", &e, &b) != 2) return false;
    if (e < 0 || b <= 0 || e > b) return false;
    evaluation = e;
    budget = b;
    return true;
}

bool parse_key_report(const std::string& text, KeyDetection& out, std::string& error) {
    namespace tj = analyze::tonematch_json;
    const char* doc = "key report";
    json::Value root;
    if (!tj::parse_root(text, root, doc, error)) return false;
    static const auto keys = {"pass", "schema", "key", "needs_confirmation"};
    std::string pass;
    std::int64_t schema = 0;
    KeyDetection k;
    if (!tj::keys_ok(root, keys, keys, doc, error) || !tj::read_string(root, "pass", pass, doc, error) ||
        !tj::read_int(root, "schema", schema, doc, error) ||
        !tj::read_bool(root, "needs_confirmation", k.needs_confirmation, doc, error))
        return false;
    if (pass != "vocalglue.key" || schema != analyze::kVocalGlueReportSchema) {
        error = "key report: not a vocalglue.key report of schema " + std::to_string(analyze::kVocalGlueReportSchema);
        return false;
    }
    if (!analyze::parse_key_estimate(*root.find("key"), k.key, error)) return false;
    out = k;
    return true;
}

std::string harmony_stem(const std::string& vocal_path) {
    std::string s = fs::path(vocal_path).stem().string();
    for (char& c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '_';
    return s.empty() ? "vocal" : s;
}

std::string harmony_preview_name(const std::string& vocal_path) { return harmony_stem(vocal_path) + "_harmony_preview.wav"; }

}  // namespace sonora::ui_vocal_glue
