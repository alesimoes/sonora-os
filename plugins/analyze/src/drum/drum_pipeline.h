// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum baseline (ADR-0325 §2, ADR-0326 §2): measure the
// reference's clean hits, play the owner's clean hits through the chain
// gate -> eq -> transient -> compressor -> saturator -> eq and let CMA-ES
// (the guitar pass's searcher) move the chain's parameters until the owner's
// averaged hit measures like the reference's. The command
// (app/cmd_tonematch_drum.cpp) does files, arguments and exit codes around
// it; tests drive it with synthetic buffers. Offline only.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/hit_features.h"
#include "sonora/analyze/tone_search.h"
#include "sonora/analyze/tonematch_drum.h"

namespace sonora::analyze::drum {

// Measures the features of the hits whose onsets (samples) are given, at
// 48 kHz mono: the reference's side of the comparison, and every candidate's
// (the onsets of the owner's hit reel).
class DrumFeatureExtractor final : public FeatureExtractor {
public:
    DrumFeatureExtractor(InstrumentClass cls, std::vector<std::size_t> onsets)
        : cls_(cls), onsets_(std::move(onsets)) {}
    bool extract(const MonoBuffer& audio, const InstrumentProfile& profile, FeatureSet& out,
                 std::string& error) override;

private:
    InstrumentClass cls_;
    std::vector<std::size_t> onsets_;
};

// The chain a search starts from: every stage transparent (ADR-0326 §2), the
// parameters the profile may move listed so search_dims() finds them. With
// the reference's and the owner's hit features the post EQ starts at the four
// largest differences between their spectra; without them it is transparent.
ChainProposal drum_seed_chain(InstrumentClass cls, const FeatureSet* reference = nullptr,
                              const FeatureSet* owner = nullptr);

// The owner's clean hits cut out and laid end to end (100 ms of lead-in, the
// hit's window, 100 ms of tail each, faded at the joins so a join is not an
// onset): what a candidate chain renders, so a search costs seconds, not the
// region's length. `onsets` are the hits' onsets in the reel, in samples.
struct HitReel {
    MonoBuffer audio;
    std::vector<std::size_t> onsets;
};
HitReel make_hit_reel(const std::vector<float>& x, const std::vector<std::size_t>& onsets, InstrumentClass cls);

// Residual rows and the tier the measurement earns (ADR-0326 §3).
struct DrumVerdict {
    sonora::tonematch::Tier tier = sonora::tonematch::Tier::NotReached;
    std::vector<FeatureRow> rows;
};
DrumVerdict judge_drum(InstrumentClass cls, sonora::tonematch::Mode mode, bool voice, const FeatureSet& reference,
                       const FeatureSet& ours);

struct DrumPipelineInput {
    InstrumentClass cls = InstrumentClass::Kick;
    sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated;  // Isolated or Mix
    bool voice = false;
    MonoBuffer owner;  // the owner's track region, 48 kHz mono
    double owner_start_s = 0.0;
    MonoBuffer reference;  // the reference region, 48 kHz mono; already isolated in mode Mix
    // Mode Mix: the region before isolation. The stem has lost what HPSS calls
    // harmonic, and a kick's 60 Hz body is that, so a kick in the stem reads as
    // a click and is told from a snare by nothing. Hits are found and classed
    // on this, and measured on `reference` at the same onsets. Empty: `reference`.
    MonoBuffer reference_mix;
    double reference_start_s = 0.0;
    int budget = kSearchBudget;
    std::uint64_t rng_seed = kSearchSeed;
};

struct DrumPipelineOutput {
    TonematchDrumReport report;
    ChainProposal chain;
    HitMap owner_hits;
    HitMap reference_hits;
    FeatureSet reference_features;
    FeatureSet result_features;
    int evaluations = 0;
};

// False with `error` on a failure: a class mismatch, too few clean hits
// (the message says which side and suggests another region), a renderer
// error. `cancelled` is set when the progress sink stopped the search.
bool run_tonematch_drum(const DrumPipelineInput& in, ChainRenderer& renderer, ToneSearcher& searcher,
                        SearchProgress& progress, DrumPipelineOutput& out, bool& cancelled, std::string& error);

}  // namespace sonora::analyze::drum
