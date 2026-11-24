// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <cstdio>

#include "drum_pipeline.h"
#include "sonora/analyze/drum_features.h"
#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::drum {
namespace {

namespace tmn = sonora::tonematch;

std::string fmt(const char* f, double v) {
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

const char* unit_of(const FeatureTolerance& t) {
    if (t.metric == FeatureMetric::Relative) return "ratio";
    if (t.value == "flatness") return "ratio";
    if (t.value.size() > 3 && t.value.compare(t.value.size() - 3, 3, "_ms") == 0) return "ms";
    return "dB";
}

std::string miss_reason(const FeatureTolerance& t, const FeatureValue& ref, const FeatureValue& ours, double d) {
    const std::string name = t.family + "." + t.value;
    if (t.family == "decay")
        return "Decay: reference " + fmt("%.0f", ref.values[0]) + " ms, yours " + fmt("%.0f", ours.values[0]) +
               " ms; a gate or expander can shorten it, nothing in the chain can lengthen it";
    return name + " is off by " + fmt("%.2f", d) + " " + unit_of(t) + " (gate " + fmt("%.2f", t.tolerance) + ")";
}

// The rows of `tols` judged on what both sides measured. `all` turns false on
// any miss, including a value the owner's hits do not measure at all.
std::vector<FeatureRow> judge_rows(const ToneTolerances& tols, const FeatureSet& ref, const FeatureSet& ours,
                                   bool& all) {
    std::vector<FeatureRow> rows;
    for (const FeatureTolerance& t : tols) {
        const FeatureValue* r = ref.find(t.family, t.value);
        const FeatureValue* o = ours.find(t.family, t.value);
        if (!r || !r->valid) continue;  // nothing to match
        FeatureRow row;
        row.name = t.family + "." + t.value;
        row.unit = unit_of(t);
        row.gate = static_cast<float>(t.tolerance);
        if (!o || !o->valid) {
            row.passed = false;
            row.reason = row.name + " cannot be measured on your hits";
            all = false;
        } else {
            const double d = feature_distance(t.metric, r->values, o->values);
            row.residual = static_cast<float>(d);
            row.passed = std::isfinite(d) && row.residual <= row.gate;
            if (!row.passed) {
                row.reason = miss_reason(t, *r, *o, d);
                all = false;
            }
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

}  // namespace

DrumVerdict judge_drum(InstrumentClass cls, tmn::Mode mode, bool voice, const FeatureSet& reference,
                       const FeatureSet& ours) {
    DrumVerdict v;
    const DrumGates g = drum_gates(cls, mode, voice);
    bool all = true;
    v.rows = judge_rows(g.gated, reference, ours, all);
    // Body f0 without Voice: a residual the window reports, never a pass or a
    // fail (ADR-0326 §3): processing cannot retune a drum.
    for (const FeatureTolerance& t : g.residual_only) {
        const FeatureValue* r = reference.find(t.family, t.value);
        const FeatureValue* o = ours.find(t.family, t.value);
        if (!r || !r->valid || !o || !o->valid) continue;
        FeatureRow row;
        row.name = t.family + "." + t.value;
        row.unit = "ratio";
        row.gate = static_cast<float>(t.tolerance);
        row.residual = static_cast<float>(feature_distance(t.metric, r->values, o->values));
        row.passed = false;
        row.reason = "Body pitch: reference " + fmt("%.0f", r->values[0]) + " Hz, yours " +
                     fmt("%.0f", o->values[0]) + " Hz - only Voice can reach it";
        v.rows.push_back(std::move(row));
    }
    if (all) {
        v.tier = tmn::ceiling(mode);
    } else if (mode != tmn::Mode::Mix) {
        bool mix_all = true;
        judge_rows(drum_tolerances(cls), reference, ours, mix_all);
        v.tier = mix_all ? tmn::Tier::Approximate : tmn::Tier::NotReached;
    } else {
        v.tier = tmn::Tier::NotReached;
    }
    return v;
}

}  // namespace sonora::analyze::drum
