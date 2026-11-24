// SPDX-License-Identifier: GPL-3.0-or-later
#include "tiers.h"

#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::neural {
namespace {

namespace tm = sonora::tonematch;
using tm::Tier;

constexpr double kNone = -1.0;  // no gate at that tier for the row

// One feature row of the plan's §1.1 table. `exact` and `matched` are the
// tighter gates of ADR-0324 §4 (kNone: that tier does not constrain the
// row); the Approximate gate is the profile's ADR-0309 tolerance. `scale`
// turns a distance into the unit shown (a relative decay into percent).
struct GateRow {
    const char* family;
    const char* value;
    const char* name;
    const char* label;
    const char* unit;
    double scale;
    double exact;
    double matched;
};

const GateRow kGates[] = {
    {"spectrum", "fine_db", "spectrum", "Spectrum", "dB", 1.0, 0.5, 1.0},
    {"timbre", "mfcc", "mfcc", "Timbre", "distance", 1.0, kNone, 1.5},
    {"harmonics", "levels_db", "harmonics_h2_h7", "Distortion", "dB", 1.0, 1.0, 2.0},
    {"harmonics", "odd_even_db", "odd_even", "Odd/even balance", "dB", 1.0, kNone, 1.5},
    {"harmonics", "slope_db_per_10db", "distortion_slope", "Distortion slope", "dB/10 dB", 1.0, kNone, 1.5},
    {"dynamics", "crest_db", "crest", "Dynamics (crest)", "dB", 1.0, 0.5, 1.0},
    {"dynamics", "onset_sustain_db", "onset_sustain", "Dynamics (attack)", "dB", 1.0, kNone, kNone},
    {"dynamics", "decay_ms", "decay", "Decay", "%", 100.0, kNone, 15.0},
    {"fizz", "flatness", "fizz_flatness", "Fizz (flatness)", "ratio", 1.0, kNone, kNone},
    {"fizz", "level_db", "fizz_level", "Fizz", "dB", 1.0, kNone, 1.5},
};

const GateRow* find_gate(const FeatureTolerance& t) {
    for (const GateRow& g : kGates)
        if (t.family == g.family && t.value == g.value) return &g;
    return nullptr;
}

// Which tiers a measured row meets, bottom up: a tier counts only when every
// tier below it does too (the Approximate tolerance is the floor).
Tier reached(bool judged, double residual, const GateRow& g, double tolerance, Tier ceiling_tier) {
    if (!judged) return tm::tier_within(Tier::Approximate, ceiling_tier) ? Tier::Approximate : ceiling_tier;
    Tier t = Tier::NotReached;
    const double r = residual * g.scale;
    if (r > tolerance * g.scale) return t;
    t = Tier::Approximate;
    if (g.matched != kNone && r > g.matched) return t;
    if (tm::tier_within(Tier::Matched, ceiling_tier)) t = Tier::Matched;
    else return t;
    if (g.exact != kNone && r > g.exact) return t;
    if (tm::tier_within(Tier::Exact, ceiling_tier)) t = Tier::Exact;
    return t;
}

// Worse of two tiers.
Tier lower(Tier a, Tier b) { return tm::tier_within(a, b) ? a : b; }

double gate_for_ceiling(const GateRow& g, double tolerance, Tier ceiling_tier) {
    if (ceiling_tier == Tier::Exact && g.exact != kNone) return g.exact;
    if ((ceiling_tier == Tier::Exact || ceiling_tier == Tier::Matched) && g.matched != kNone) return g.matched;
    return tolerance * g.scale;
}

std::string figure(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2g", v);
    return buf;
}

std::string miss_reason(const GateRow& g, double residual, const char* producer) {
    return std::string(g.label) + ": residual " + figure(residual) + " " + g.unit + " - beyond what the " + producer +
           " reached";
}

}  // namespace

double normalised_score(const InstrumentProfile& profile, const std::vector<FeatureResidual>& residuals) {
    if (residuals.empty()) return kScoreWorst;
    double wsum = 0.0;
    for (const auto& r : residuals) {
        double w = 1.0;
        for (const auto& fw : profile.weights)
            if (fw.family == r.family) w = fw.weight;
        wsum += w;
    }
    const double cost = search_cost(profile, residuals);
    if (!std::isfinite(cost) || wsum <= 0.0) return kScoreWorst;
    return std::fmin(cost / wsum, kScoreWorst);
}

TierResult evaluate_tiers(const TierRequest& req, const InstrumentProfile& profile) {
    TierResult out;
    const Tier mode_ceiling = tm::ceiling(req.mode);
    // A chain, or a network without its held-out pair, is never sample-exact.
    const Tier ceiling_tier = (req.mode == tm::Mode::Capture && !req.has_esr) ? Tier::Matched : mode_ceiling;
    Tier tier = ceiling_tier;
    bool any_judged = false;

    if (req.has_esr) {
        FeatureRow row{"esr", "ratio", static_cast<float>(req.esr), static_cast<float>(kCaptureEsrGate), false, ""};
        row.passed = req.esr <= kCaptureEsrGate;
        if (!row.passed) {
            row.reason = "Held-out match: error-to-signal " + figure(req.esr) + " - beyond what the " + req.producer +
                         " reached";
            tier = lower(tier, Tier::Matched);
        }
        out.rows.push_back(row);
    }

    for (const FeatureTolerance& t : profile.tolerances) {
        const GateRow* g = find_gate(t);
        if (g == nullptr) continue;
        const FeatureValue* r = req.reference->find(t.family, t.value);
        const FeatureValue* o = req.ours->find(t.family, t.value);
        const bool judged = r && o && r->valid && o->valid;
        // Unmeasurable on both sides (e.g. no note decays to 10 % before the
        // next one, in the reference and in ours alike) is no evidence of a
        // mismatch: the row is shown, and constrains no tier. Only a row one
        // side measures and the other cannot caps the tier at Approximate.
        // Capping both-absent rows kept the exact network of a capture
        // (held-out error 0) at Approximate.
        const bool absent_both = (!r || !r->valid) && (!o || !o->valid);
        if (absent_both) {
            FeatureRow row{g->name, g->unit, 0.0f, static_cast<float>(gate_for_ceiling(*g, t.tolerance, ceiling_tier)),
                           true, std::string(g->label) + ": not measurable in either, not judged"};
            out.rows.push_back(row);
            continue;
        }
        const double d = judged ? feature_distance(t.metric, r->values, o->values) : 0.0;
        const bool finite = judged && std::isfinite(d);
        any_judged = any_judged || finite;
        const double shown = finite ? d * g->scale : 0.0;
        const double gate = gate_for_ceiling(*g, t.tolerance, ceiling_tier);
        FeatureRow row{g->name, g->unit, static_cast<float>(shown), static_cast<float>(gate), finite && shown <= gate, ""};
        if (!judged || !finite)
            row.reason = std::string(g->label) + ": not measurable on one side - cannot claim more than Approximate";
        else if (!row.passed)
            row.reason = miss_reason(*g, shown, req.producer);
        out.rows.push_back(row);
        tier = lower(tier, reached(finite, d, *g, t.tolerance, ceiling_tier));
    }
    out.tier = any_judged ? tier : Tier::NotReached;
    return out;
}

std::vector<std::pair<std::string, float>> row_scores(const std::vector<FeatureRow>& rows) {
    std::vector<std::pair<std::string, float>> s;
    for (const auto& r : rows) s.emplace_back(r.name, r.residual);
    return s;
}

}  // namespace sonora::analyze::neural
