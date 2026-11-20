// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the Mix Balance seams (ADR-0315 §4), so the command, the
// planner and the UI's view model run without the native processors or
// the real feature passes:
// - FakeMixRenderer: ChainMixRenderer over a gain-only strip renderer whose
//   gain is the eq's "output" parameter (dB). Deterministic and cheap.
// - FakeMixFeatureExtractor: bus RMS level (dB) in every band, so the
//   spectrum is flat; broadband crest; one masking cell per track pair
//   whose levels are within the window, on band 10. Dynamics invalid.
// - FakeMixBalanceSearcher: renders the empty proposal once, measures,
//   fills residuals, returns it; honours cancel.
// Offline only; allocates.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_search.h"

namespace sonora::analyze {

class FakeGainStripRenderer final : public ChainRenderer {
public:
    bool render(const ChainProposal& chain, const MonoBuffer& in, MonoBuffer& out, std::string& error) override {
        ++renders;
        if (in.samples.empty()) {
            error = "fake strip: empty input";
            return false;
        }
        double db = 0.0;
        for (const auto& s : chain.steps)
            if (s.plugin_id == "eq")
                for (const auto& p : s.params)
                    if (p.id == "output") db += p.value;
        const float g = static_cast<float>(std::pow(10.0, db / 20.0));
        out.sample_rate = in.sample_rate;
        out.samples.resize(in.samples.size());
        for (std::size_t i = 0; i < in.samples.size(); ++i) out.samples[i] = g * in.samples[i];
        return true;
    }

    int renders = 0;
};

class FakeMixRenderer final : public MixRenderer {
public:
    bool render(const MixBalanceProposal& p, const std::vector<MixTrackInput>& tracks,
                std::vector<MonoBuffer>& track_out, MonoBuffer& bus_out, std::string& error) override {
        ChainMixRenderer mix(strip);
        return mix.render(p, tracks, track_out, bus_out, error);
    }

    FakeGainStripRenderer strip;
};

namespace mix_fakes_detail {

inline void level_and_peak(const MonoBuffer& b, double& rms_db, double& peak) {
    double sq = 0.0;
    peak = 0.0;
    for (float s : b.samples) {
        sq += double(s) * s;
        peak = std::fmax(peak, std::fabs(double(s)));
    }
    const double rms = b.samples.empty() ? 0.0 : std::sqrt(sq / double(b.samples.size()));
    rms_db = 20.0 * std::log10(std::fmax(rms, 1e-12));
}

}  // namespace mix_fakes_detail

class FakeMixFeatureExtractor final : public MixFeatureExtractor {
public:
    bool extract(const std::vector<MixTrackInput>& inputs, const std::vector<MonoBuffer>& tracks,
                 const MonoBuffer& bus, MixFeatures& out, std::string& error) override {
        if (inputs.size() != tracks.size() || bus.samples.empty()) {
            error = "fake extractor: tracks and inputs disagree, or the bus is empty";
            return false;
        }
        double bus_db = 0.0, peak = 0.0;
        mix_fakes_detail::level_and_peak(bus, bus_db, peak);
        out = MixFeatures{};
        out.bus_spectrum.valid = true;
        out.bus_spectrum.db.fill(0.0);  // relative levels of a flat spectrum
        out.crest_valid = peak > 0.0;
        out.crest_db = out.crest_valid ? 20.0 * std::log10(peak) - bus_db : 0.0;
        out.integrated_lufs = bus_db - 0.691;  // BS.1770 offset, no weighting
        std::vector<double> levels(tracks.size());
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            double p = 0.0;
            mix_fakes_detail::level_and_peak(tracks[i], levels[i], p);
            TrackFeatures t;
            t.track_id = inputs[i].track_id;
            t.spectrum.valid = true;
            out.tracks.push_back(t);
        }
        for (std::size_t a = 0; a < tracks.size(); ++a)
            for (std::size_t b = 0; b < tracks.size(); ++b) {
                const double gap = levels[a] - levels[b];
                if (a == b || gap < 0.0 || gap >= kMaskingWindowDb || (gap == 0.0 && a > b)) continue;
                out.masking.push_back({inputs[a].track_id, inputs[b].track_id, 10, 1.0, kMaskingWindowDb - gap});
            }
        return true;
    }
};

class FakeMixBalanceSearcher final : public MixBalanceSearcher {
public:
    bool search(const MixSearchRequest& request, MixRenderer& renderer, MixFeatureExtractor& extractor,
                SearchProgress& progress, MixSearchResult& out, std::string& error) override {
        if (request.tracks.empty()) {
            error = "fake searcher: no tracks";
            return false;
        }
        out = MixSearchResult{};
        out.proposal.leader = request.leader;
        std::vector<MonoBuffer> tracks;
        MonoBuffer bus;
        if (!renderer.render(out.proposal, request.tracks, tracks, bus, error) ||
            !extractor.extract(request.tracks, tracks, bus, out.before, error))
            return false;
        out.after = out.before;
        out.proposal.residuals =
            mix_residuals(request.target, request.tolerances, request.leader, out.before, out.after);
        out.evaluations = 1;
        progress.on_evaluation(1, 1, 0.0, out.proposal.residuals);
        out.cancelled = progress.cancelled();
        return true;
    }
};

}  // namespace sonora::analyze
