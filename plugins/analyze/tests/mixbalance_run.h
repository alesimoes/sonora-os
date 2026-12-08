// SPDX-License-Identifier: GPL-3.0-or-later
//
// The product path for the Mix Balance tests: the real renderer (the native
// eq and multiband), the real extractor, the real searcher.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "chain_renderer.h"
#include "mb_extractor.h"
#include "mb_measure.h"
#include "mb_searcher.h"
#include "mb_stages.h"
#include "mixbalance_synth.h"

namespace sonora::analyze::test {

using namespace sonora::analyze::mixbalance;

class QuietProgress final : public SearchProgress {
public:
    explicit QuietProgress(const std::atomic<bool>* cancel = nullptr) : cancel_(cancel) {}
    void on_evaluation(int, int, double, const std::vector<FeatureResidual>&) override { ++calls; }
    bool cancelled() const override { return cancel_ && cancel_->load(); }
    int calls = 0;

private:
    const std::atomic<bool>* cancel_;
};

// A target that is this mix's own shape: what "balanced" means in the test.
inline bool target_of_tracks(const std::vector<MixTrackInput>& tracks, MixTarget& out) {
    MixFeatures f;
    Spectrogram spec;
    std::string err;
    if (!extract_bus_features(sum_tracks(tracks), f, spec, err)) return false;
    out = MixTarget{};
    out.provisional = false;
    out.curve.genre = MixGenre::Flat;
    out.curve.spectrum_db = f.bus_spectrum.db;
    out.curve.dynamics_db = f.bus_dynamics.db;
    out.curve.crest_db = f.crest_db;
    return true;
}

struct SearchRun {
    MixSearchResult result;
    std::string error;
    double seconds = 0.0;
    bool ok = false;
};

inline SearchRun search_mix(const std::vector<MixTrackInput>& tracks, const MixTarget& target, const std::string& leader,
                            double budget_s = 60.0, const std::atomic<bool>* cancel = nullptr,
                            const MaskRule& masking = {}) {
    MixSearchRequest req;
    req.tracks = tracks;
    req.leader = leader;
    req.masking = masking;
    req.target = target;
    req.budget_seconds = budget_s;
    tonematch::NativeChainRenderer strip;
    ChainMixRenderer renderer(strip);
    NativeMixFeatureExtractor extractor;
    NativeMixBalanceSearcher searcher;
    QuietProgress progress(cancel);
    SearchRun run;
    const auto t0 = std::chrono::steady_clock::now();
    run.ok = searcher.search(req, renderer, extractor, progress, run.result, run.error);
    run.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return run;
}

inline double deviation_from(const MixFeatures& f, const MixTarget& t) {
    return band_max_deviation(f.bus_spectrum.db, t.curve.spectrum_db);
}

inline double mean_abs_deviation(const MixBandArray& a, const MixBandArray& b) {
    MixBandArray dev{};
    spectrum_deviation(a, b, dev);
    double m = 0.0;
    for (double d : dev) m += std::fabs(d) / double(kMixBands);
    return m;
}

inline const FeatureResidual* residual_of(const MixBalanceProposal& p, const char* family, const char* value = nullptr) {
    for (const auto& r : p.residuals)
        if (r.family == family && (!value || r.value == value)) return &r;
    return nullptr;
}

}  // namespace sonora::analyze::test
