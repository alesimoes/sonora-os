// SPDX-License-Identifier: GPL-3.0-or-later
// The predictor's ship gate, measured (predictor_gate.h).
#include "predictor_gate.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sonora/json/json.h"
#include "tone_audio.h"
#include "tone_isolate.h"
#include "tonematch_pipeline.h"

namespace sonora::analyze::predictor_gate {

namespace {

namespace tm = sonora::analyze::tonematch;
using json::Value;

bool whole(const Value& v, std::int64_t& out) { return v.to_int64(out) && out >= 0; }

bool parse_source(const Value& s, Job& job, std::string& error) {
    if (!s.is_object()) return error = "gate job: source must be an object", false;
    for (const auto& [k, v] : s.members()) {
        std::int64_t n = 0;
        double d = 0.0;
        if (k == "kind") {
            if (!v.is_string() || v.text() != "synthetic") return error = "gate job: source.kind must be synthetic", false;
        } else if (k == "seconds") {
            if (!v.to_double(d) || !(d >= 0.5) || !(d <= render_batch::kMaxClipSeconds))
                return error = "gate job: source.seconds must be 0.5 to 12", false;
            job.source.seconds = d;
        } else if (k == "seed") {
            if (!whole(v, n)) return error = "gate job: source.seed must be a whole number", false;
            job.source.seed = static_cast<std::uint64_t>(n);
        } else {
            return error = "gate job: unknown source key '" + k + "'", false;
        }
    }
    return true;
}

std::string trace_json(const Trace& t) {
    char buf[200];
    std::snprintf(buf, sizeof buf, "{\"verdict\":\"%s\",\"evaluations\":%d,\"first_amber\":%d,\"first_green\":%d,\"cost\":%.6g}",
                  verdict_name(t.final_verdict), t.evaluations, t.first_amber, t.first_green, t.cost);
    return buf;
}

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return out + "\"";
}

}  // namespace

bool parse_job(const std::string& text, Job& out, std::string& error) {
    Value root;
    json::Error je;
    if (!json::parse(text, root, je)) return error = "gate job: " + je.message, false;
    if (!root.is_object()) return error = "gate job: must be a JSON object", false;
    Job job;
    for (const auto& [k, v] : root.members()) {
        std::int64_t n = 0;
        if (k == "schema") {
            if (!v.to_int64(n) || n != kJobSchema) return error = "gate job: schema must be 1", false;
        } else if (k == "class") {
            if (!v.is_string() || !parse_instrument_class(v.text(), job.cls)) return error = "gate job: unknown class", false;
        } else if (k == "seed") {
            if (!whole(v, n)) return error = "gate job: seed must be a whole number", false;
            job.seed = static_cast<std::uint64_t>(n);
        } else if (k == "first") {
            if (!whole(v, job.first)) return error = "gate job: first must be >= 0", false;
        } else if (k == "count") {
            if (!whole(v, job.count) || job.count < 1 || job.count > 100000)
                return error = "gate job: count must be 1 to 100000", false;
        } else if (k == "budget") {
            if (!whole(v, n) || n < 1 || n > 100000) return error = "gate job: budget must be 1 to 100000", false;
            job.budget = static_cast<int>(n);
        } else if (k == "rng_seeds") {
            if (!v.is_array() || v.items().empty() || v.items().size() > 64)
                return error = "gate job: rng_seeds must list 1 to 64 seeds", false;
            for (const Value& s : v.items()) {
                if (!whole(s, n)) return error = "gate job: an rng seed must be a whole number", false;
                job.rng_seeds.push_back(static_cast<std::uint64_t>(n));
            }
        } else if (k == "source") {
            if (!parse_source(v, job, error)) return false;
        } else {
            return error = "gate job: unknown key '" + k + "'", false;
        }
    }
    if (job.count < 1) return error = "gate job: count is required", false;
    if (job.rng_seeds.empty()) return error = "gate job: rng_seeds is required", false;
    if (job.cls != InstrumentClass::Guitar) return error = "gate job: only the guitar head is measured here", false;
    out = std::move(job);
    return true;
}

Verdict worst_verdict(const std::vector<FeatureResidual>& residuals) {
    Verdict worst = Verdict::Green;
    for (const FeatureResidual& r : residuals) {
        const Verdict v = verdict_for(static_cast<float>(r.distance), static_cast<float>(r.tolerance));
        worst = std::max(worst, v);
    }
    // No residual could be judged: nothing was matched.
    return residuals.empty() ? Verdict::Red : worst;
}

void TraceProgress::on_evaluation(int evaluation, int, double best_cost, const std::vector<FeatureResidual>& best) {
    const Verdict now = worst_verdict(best);
    if (now != Verdict::Red && trace_.first_amber == 0) trace_.first_amber = evaluation;
    if (now == Verdict::Green && trace_.first_green == 0) trace_.first_green = evaluation;
    if (target_cost_ >= 0.0 && reached_ == 0 && best_cost <= target_cost_) reached_ = evaluation;
    trace_.final_verdict = now;
    trace_.evaluations = evaluation;
    trace_.cost = best_cost;
}

bool run_pair(const Job& job, const MonoBuffer& clip, std::int64_t index, std::uint64_t rng_seed,
              ChainRenderer& renderer, ToneSearcher& searcher, ParamPredictor* predictor, Row& out,
              std::string& error) {
    tm::PipelineInput in;
    if (!instrument_profile(job.cls, in.profile, error)) return false;
    const ChainProposal base = tm::guitar_seed_chain(in.profile);
    const auto dims = tm::search_dims(in.profile, base);
    std::vector<double> u;
    const ChainProposal target = render_batch::sample_chain(job.seed, index, dims, base, u);

    // The reference region, as the command prepares one: 48 kHz, isolated.
    MonoBuffer rendered, r48;
    if (!renderer.render(target, clip, rendered, error) || !tm::resample_mono(rendered, tm::kAnalysisRate, r48, error) ||
        !tm::isolate_guitar(r48, IsolateMode::Hpss, in.reference, error))
        return false;
    in.reference_name = "gate target";
    in.isolate = IsolateMode::Hpss;
    in.di = clip;
    in.budget = job.budget;
    in.rng_seed = rng_seed;

    Row row;
    row.index = index;
    row.rng_seed = rng_seed;
    TonematchReport report;
    bool cancelled = false;

    in.warm_mode = WarmStartMode::Off;
    TraceProgress off;
    if (!tm::run_tonematch(in, renderer, searcher, off, report, cancelled, error)) return false;
    row.off = off.trace();

    in.warm_mode = WarmStartMode::Auto;
    in.predictor = predictor;
    TraceProgress warm(row.off.cost);
    if (!tm::run_tonematch(in, renderer, searcher, warm, report, cancelled, error)) return false;
    row.warm = warm.trace();
    row.reach_off_cost = warm.reached_target();
    if (report.warm_start) {
        row.used = report.warm_start->outcome.used;
        row.model_id = report.warm_start->outcome.model_id;
        row.reason = report.warm_start->outcome.reason;
    }
    out = std::move(row);
    return true;
}

std::string header_line(const Job& job) {
    std::string seeds;
    for (const std::uint64_t s : job.rng_seeds) seeds += (seeds.empty() ? "" : ",") + std::to_string(s);
    char buf[160];
    std::snprintf(buf, sizeof buf, ",\"source\":{\"kind\":\"synthetic\",\"seconds\":%.6g,\"seed\":%llu}}",
                  job.source.seconds, static_cast<unsigned long long>(job.source.seed));
    return "{\"schema\":" + std::to_string(kRowsSchema) + ",\"class\":\"" + instrument_class_name(job.cls) +
           "\",\"seed\":" + std::to_string(job.seed) + ",\"first\":" + std::to_string(job.first) +
           ",\"count\":" + std::to_string(job.count) + ",\"budget\":" + std::to_string(job.budget) +
           ",\"rng_seeds\":[" + seeds + "]" + buf;
}

std::string row_line(const Row& r) {
    return "{\"i\":" + std::to_string(r.index) + ",\"rng_seed\":" + std::to_string(r.rng_seed) +
           ",\"off\":" + trace_json(r.off) + ",\"warm\":" + trace_json(r.warm) +
           ",\"used\":" + (r.used ? "true" : "false") + ",\"model_id\":" + quoted(r.model_id) +
           ",\"reason\":" + quoted(r.reason) + ",\"reach_off_cost\":" + std::to_string(r.reach_off_cost) + "}";
}

}  // namespace sonora::analyze::predictor_gate
