// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant's search seams (ADR-0318 §5). The pattern and the
// shared types are ADR-0309's (ChainProposal, FeatureResidual, Verdict,
// SearchProgress, the population and the seed); what differs is that a
// master is stereo, so rendering and measuring take a StereoBuffer. The
// real renderer (S3) generalises the tonematch renderer's implementation
// so one class serves both seams; it is not forked.
//
// The crest limit is a hard constraint: master_search_cost() is infinite
// past it, whatever the weights, so loudness never wins silently.
// Offline only (sonora-analyze); allocates.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/analyze/master_report.h"
#include "sonora/analyze/tone_search.h"

namespace sonora::analyze {

// Budget (ADR-0318 §5): population as ADR-0309, at most 300 excerpt renders,
// 40 under SONORA_DSP_QUICK; a fixed seed so a report is reproducible.
constexpr int kMasterSearchBudget = 300;
constexpr int kMasterSearchBudgetQuick = 40;
constexpr std::uint64_t kMasterSearchSeed = 0x5eed0318u;
// One bounded gain correction before the limiter when the whole-song
// verification misses the target by more than the tolerance.
constexpr double kMasterVerifyGainFixDb = 1.0;

struct StereoBuffer {
    std::vector<float> left;
    std::vector<float> right;
    double sample_rate = 48000.0;
};

class MasterRenderer {
public:
    virtual ~MasterRenderer() = default;
    // Render `in` through `chain` (Master steps, in order). Latency is
    // compensated: out[i] lines up with in[i]. Same length and rate.
    // `gr_peak_db`/`gr_average_db` report the chain's gain reduction.
    virtual bool render(const ChainProposal& chain, const StereoBuffer& in, StereoBuffer& out, double& gr_peak_db,
                        double& gr_average_db, std::string& error) = 0;
};

class MasterMeasurer {
public:
    virtual ~MasterMeasurer() = default;
    virtual bool measure(const StereoBuffer& audio, const SpectralTarget& curve, MasterDiagnosis& out,
                         std::string& error) = 0;
};

struct MasterSearchRequest {
    LoudnessTarget target;
    SpectralTarget curve;
    MasterTolerances tolerances;
    StereoBuffer excerpt;      // the loudest 15 s
    // The quietest 10 s above -40 LUFS, rendered apart so the chain's gain
    // reduction on quiet material is measured on its own. Empty: none (a
    // song no longer than the excerpt). Additive to the PR-A contract (PR-B).
    StereoBuffer quiet;
    MasterDiagnosis input;     // of the whole mix, untreated
    ChainProposal seed;        // the analytic first guess (master_space.h)
    // ADR-0046's rule table as a first guess (PR-D). Empty steps: none (no
    // table loaded, or the rule pass could not read the mix). The searcher
    // starts from the one of the two that costs less.
    ChainProposal alt_seed;
    int budget = kMasterSearchBudget;
    std::uint64_t rng_seed = kMasterSearchSeed;
    // The console's low shelf may lift, never cut (MasterLowEnd::Keep and More).
    bool keep_low_end = false;
};

struct MasterSearchResult {
    ChainProposal proposal;  // best chain respecting the crest limit, residuals filled
    MasterDiagnosis after;
    MasterCost cost;
    double search_cost = 0.0;
    int evaluations = 0;
    bool stopped_at_budget = false;
    bool cancelled = false;
    // Which first guess the best chain grew from: "analytic" or "rules".
    std::string seed_used = "analytic";
};

class MasterSearcher {
public:
    virtual ~MasterSearcher() = default;
    // false only on a failure; a search that ends red is a success with
    // honest residuals.
    virtual bool search(const MasterSearchRequest& request, MasterRenderer& renderer, MasterMeasurer& measurer,
                        SearchProgress& progress, MasterSearchResult& out, std::string& error) = 0;
};

// The measures of ADR-0318 §3 as residuals, family "master". Bands outside
// the diagnosis' valid set are skipped. Correlation and mono loss are one
// row each (the worst band), so the report stays short.
inline std::vector<FeatureResidual> master_residuals(const LoudnessTarget& t, const MasterTolerances& tol,
                                                     const MasterDiagnosis& input, const MasterDiagnosis& after,
                                                     const MasterCost& cost) {
    std::vector<FeatureResidual> out;
    auto add = [&out](const char* value, double distance, double tolerance) {
        FeatureResidual r;
        r.family = "master";
        r.value = value;
        r.distance = distance;
        r.tolerance = tolerance;
        r.verdict = verdict_for(distance, tolerance);
        out.push_back(std::move(r));
    };
    add("integrated_lufs", std::fabs(after.integrated_lufs - t.lufs), tol.lufs_lu);
    // A ceiling is met or not: overshoot plus a hair, so at the ceiling is green.
    add("true_peak", std::fmax(0.0, after.true_peak_dbtp - t.ceiling_dbtp) + 1e-9, 1e-6);
    double core = 0.0, edge = 0.0, sq = 0.0, mono = 0.0;
    int n = 0;
    for (int i = 0; i < kThirdOctaveBands; ++i) {
        if (!after.band_valid[i]) continue;
        const double d = std::fabs(after.deviation_db[i]);
        double& worst = band_is_core(i) ? core : edge;
        worst = std::fmax(worst, d);
        sq += d * d;
        ++n;
        if (kThirdOctaveHz[i] >= 60.0 && kThirdOctaveHz[i] <= 8000.0) mono = std::fmax(mono, after.mono_loss_db[i]);
    }
    add("band_core", core, tol.band_core_db);
    add("band_edge", edge, tol.band_edge_db);
    add("band_rms", n ? std::sqrt(sq / n) : 0.0, tol.band_rms_db);
    add("crest_loss", std::fmax(0.0, crest_loss_db(cost)), tol.crest_loss_db);
    add("quiet_gr", std::fmax(0.0, after.quiet_gr_db), tol.quiet_gr_db);
    const double floor = std::fmax(tol.correlation_min, input.correlation - tol.correlation_drop);
    add("correlation", std::fmax(0.0, floor - after.correlation) + 1e-9, 1e-6);
    add("mono_loss", mono, tol.mono_loss_db);
    return out;
}

// Sum of distance / tolerance; infinite when the crest loss is past its
// limit or any distance is not finite. Weights cannot buy back the crest.
inline double master_search_cost(const std::vector<FeatureResidual>& residuals, const MasterTolerances& tol,
                                 const MasterCost& cost) {
    if (!(crest_loss_db(cost) <= tol.crest_loss_db)) return HUGE_VAL;
    double c = 0.0;
    for (const auto& r : residuals) {
        if (!std::isfinite(r.distance)) return HUGE_VAL;
        c += r.distance / r.tolerance;
    }
    return c;
}

}  // namespace sonora::analyze
