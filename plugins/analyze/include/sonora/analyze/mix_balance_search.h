// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Balance seams (ADR-0315 §4): render every track through its
// proposed chain, sum them, render the bus chain, measure, move the
// parameters. Each step is an interface so the command, the planner and
// the UI's view model are tested with fakes (mix_balance_fakes.h).
//
// ADR-0309's ChainRenderer renders one input. Mix Balance needs N inputs
// summed; rather than amend that interface, ChainMixRenderer composes it:
// each strip is one ChainRenderer call, so the real renderer of ADR-0309
// PR-B serves both passes unchanged. Searches report through ADR-0309's
// SearchProgress. Offline only; allocates.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/mix_balance_features.h"
#include "sonora/analyze/mix_balance_mask_rule.h"
#include "sonora/analyze/mix_balance_proposal.h"
#include "sonora/analyze/mix_balance_target.h"
#include "sonora/analyze/tone_search.h"

namespace sonora::analyze {

// Wall-clock budget for 40 tracks x 4 min (ADR-0315 §4); QUICK for tests.
constexpr double kMixSearchBudgetSeconds = 180.0;
constexpr double kMixSearchBudgetSecondsQuick = 20.0;
constexpr std::uint64_t kMixSearchSeed = 0x5eed0315u;
// A masking cell at or below this counts as cleared (the window's edge).
constexpr double kMaskingClearedDb = 0.5;

// One track's pre-fader render, mono (stereo image is out of the metric).
struct MixTrackInput {
    std::string track_id;
    MonoBuffer audio;
};

class MixRenderer {
public:
    virtual ~MixRenderer() = default;
    // Each track through its chain in `p` (none = unchanged), summed, then
    // through `p.bus`. Latency compensated; every output as long as the
    // inputs, which share one length and rate.
    virtual bool render(const MixBalanceProposal& p, const std::vector<MixTrackInput>& tracks,
                        std::vector<MonoBuffer>& track_out, MonoBuffer& bus_out, std::string& error) = 0;
};

class MixFeatureExtractor {
public:
    virtual ~MixFeatureExtractor() = default;
    // Bus figures from `bus`, per-track bands and masking from `tracks`
    // (ids from `inputs`, same order). Normalises to -23 LUFS itself.
    virtual bool extract(const std::vector<MixTrackInput>& inputs, const std::vector<MonoBuffer>& tracks,
                         const MonoBuffer& bus, MixFeatures& out, std::string& error) = 0;
};

struct MixSearchRequest {
    std::vector<MixTrackInput> tracks;
    std::string leader;  // empty = none
    // Roles and sub-buses by track id; the searcher sets its leader from
    // `leader` (mix_balance_mask_rule.h).
    MaskRule masking;
    MixTarget target;
    MixTolerances tolerances;
    MixLimits limits;
    double budget_seconds = kMixSearchBudgetSeconds;
    std::uint64_t rng_seed = kMixSearchSeed;
};

struct MixSearchResult {
    MixBalanceProposal proposal;  // valid against the request's limits
    MixFeatures before;
    MixFeatures after;
    int evaluations = 0;
    bool stopped_at_budget = false;
    bool cancelled = false;
};

class MixBalanceSearcher {
public:
    virtual ~MixBalanceSearcher() = default;
    // false only on a failure (render or extract error, no tracks); a
    // search that ends amber or red is a success with honest residuals.
    virtual bool search(const MixSearchRequest& request, MixRenderer& renderer, MixFeatureExtractor& extractor,
                        SearchProgress& progress, MixSearchResult& out, std::string& error) = 0;
};

// N inputs summed through ADR-0309's single-input renderer.
class ChainMixRenderer final : public MixRenderer {
public:
    explicit ChainMixRenderer(ChainRenderer& strip) : strip_(strip) {}

    bool render(const MixBalanceProposal& p, const std::vector<MixTrackInput>& tracks,
                std::vector<MonoBuffer>& track_out, MonoBuffer& bus_out, std::string& error) override {
        if (tracks.empty()) {
            error = "mix renderer: no tracks";
            return false;
        }
        const std::size_t n = tracks.front().audio.samples.size();
        const double rate = tracks.front().audio.sample_rate;
        track_out.assign(tracks.size(), MonoBuffer{});
        MonoBuffer sum;
        sum.sample_rate = rate;
        sum.samples.assign(n, 0.0f);
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            const MixTrackInput& t = tracks[i];
            if (t.audio.samples.size() != n || t.audio.sample_rate != rate) {
                error = "mix renderer: track '" + t.track_id + "' differs in length or rate";
                return false;
            }
            const ChainProposal* chain = nullptr;
            for (const auto& tc : p.tracks)
                if (tc.track_id == t.track_id) chain = &tc.chain;
            if (chain && !chain->steps.empty()) {
                if (!strip_.render(*chain, t.audio, track_out[i], error)) return false;
            } else {
                track_out[i] = t.audio;
            }
            for (std::size_t k = 0; k < n; ++k) sum.samples[k] += track_out[i].samples[k];
        }
        if (p.bus.steps.empty()) {
            bus_out = std::move(sum);
            return true;
        }
        return strip_.render(p.bus, sum, bus_out, error);
    }

private:
    ChainRenderer& strip_;
};

// The worst cell where `maskee` is masked by a track `rule` lets it be cut
// for; every cell when `rule` is null.
inline const MaskingCell* worst_cuttable_masking(const MixFeatures& f, const std::string& maskee,
                                                 const MaskRule* rule) {
    const MaskingCell* worst = nullptr;
    for (const auto& c : f.masking)
        if (c.maskee == maskee && (!rule || rule->may_cut(maskee, c.masker)) &&
            (!worst || c.contested_db > worst->contested_db))
            worst = &c;
    return worst;
}

// One residual per ADR-0315 §2 row that both sides can judge. Masking:
// the worst contested cell of a non-leader track, among the clashes `rule`
// allows a cut for (all with no rule), its tolerance taken from `before`
// (see below). Loudness: |after - before| integrated LUFS.
inline std::vector<FeatureResidual> mix_residuals(const MixTarget& target, const MixTolerances& tol,
                                                  const std::string& leader, const MixFeatures& before,
                                                  const MixFeatures& after, const MaskRule* rule = nullptr) {
    std::vector<FeatureResidual> out;
    auto add = [&out](const char* family, std::string value, double distance, double tolerance, std::string note) {
        FeatureResidual r;
        r.family = family;
        r.value = std::move(value);
        r.distance = distance;
        r.tolerance = tolerance;
        r.verdict = verdict_for(distance, tolerance);
        if (r.verdict != Verdict::Green) r.note = std::move(note);
        out.push_back(std::move(r));
    };
    if (after.bus_spectrum.valid)
        add("band_balance", "bus", band_max_deviation(target.curve.spectrum_db, after.bus_spectrum.db), tol.band_db,
            "residual beyond the eq limits");
    if (after.bus_dynamics.valid) {
        double worst = 0.0;
        for (std::size_t b = 0; b < kMixBands; ++b)
            worst = std::fmax(worst, std::fabs(after.bus_dynamics.db[b] - target.curve.dynamics_db[b]));
        add("band_dynamics", "bus", worst, tol.dynamics_db, "residual beyond the multiband limits");
    }
    if (after.crest_valid)
        add("crest", "bus", std::fabs(after.crest_db - target.curve.crest_db), tol.crest_db,
            "crest kept within its reduction limit");
    for (const auto& t : before.tracks) {
        if (t.track_id == leader) continue;
        const MaskingCell* was = worst_cuttable_masking(before, t.track_id, rule);
        if (!was) continue;
        const MaskingCell* now = worst_cuttable_masking(after, t.track_id, rule);
        // Green when the worst cell dropped by the tolerance, or to the
        // cleared floor when it started within the tolerance of it.
        const double goal = std::fmax(was->contested_db - tol.masking_improve_db, kMaskingClearedDb);
        add("masking", t.track_id, now ? now->contested_db : 0.0, goal,
            "contested band not cleared within the cut limit");
    }
    add("loudness", "bus", std::fabs(after.integrated_lufs - before.integrated_lufs), tol.loudness_lu,
        "output trim could not hold the loudness");
    return out;
}

}  // namespace sonora::analyze
