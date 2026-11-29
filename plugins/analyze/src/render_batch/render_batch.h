// SPDX-License-Identifier: GPL-3.0-or-later
//
// Batch rendering for the tone parameter predictor's training data
// (ADR-0310, plan ai.tone_match_predictor slice P2): `render(settings[], clip)
// -> features[]`, built on the interfaces the search already uses
// (ChainRenderer, FeatureExtractor), so a pair is what a search evaluation
// is: parameters in, FeatureSet out. No model, no training here.
//
// Determinism: pair i draws its point from a generator seeded by (seed, i)
// alone, so the same job gives the same bytes, and a shard (first, count)
// equals the same rows of the whole run. Memory is bounded: one clip, one
// rendered buffer, one row at a time; rows go to the sink as they are made.
// Offline only; allocates.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tone_search.h"
#include "tone_searcher.h"

namespace sonora::analyze::render_batch {

constexpr int kJobSchema = 1;
constexpr int kRowsSchema = 1;
constexpr std::uint64_t kDefaultSeed = 0x5eed0310u;
constexpr std::int64_t kMaxPairs = 10000000;
// The clip is cut to this, like the search's DI (tonematch_pipeline.h): a pair
// costs one render of it.
constexpr double kMaxClipSeconds = 12.0;

struct SyntheticSource {
    double seconds = 3.0;
    std::uint64_t seed = 7;
};

struct WavClip {
    std::string path;
    double start_s = 0.0;
    double end_s = 0.0;  // 0 = to the end
};

struct Job {
    InstrumentClass cls = InstrumentClass::Guitar;
    std::uint64_t seed = kDefaultSeed;
    std::int64_t first = 0;
    std::int64_t count = 0;
    // "measure": "reference": each render is measured the way the product
    // measures a reference region (48 kHz, the guitar isolated by HPSS, no
    // note hint from the DI), which is what the predictor is asked with.
    // The default measures it as the search measures a candidate.
    bool as_reference = false;
    bool synthetic = true;
    SyntheticSource synthetic_source;
    WavClip wav;
};

// False with `error` for a malformed job (unknown key, wrong type, a count
// outside 1..kMaxPairs, a class with no profile). Unknown keys are refused so
// a typo does not silently run the defaults.
bool parse_job(const std::string& text, Job& out, std::string& error);

// The clip the batch renders: the synthetic plucked source (seeded, free of
// any recording) or a WAV's mono sum.
bool make_clip(const Job& job, MonoBuffer& out, std::string& error);

// The chain row `index` of a job with `seed` runs: uniform in the search box,
// stepped choices rounded; `u` gets the normalised values that ran. The
// predictor's gate draws its held-out targets with the same sampler.
ChainProposal sample_chain(std::uint64_t seed, std::int64_t index, const std::vector<tonematch::SearchDim>& dims,
                           const ChainProposal& base, std::vector<double>& u);

struct Sink {
    std::function<bool(const std::string& line)> write_line;  // one JSON line, no newline
    std::function<bool()> cancelled;
    std::function<void(std::int64_t done, std::int64_t total)> progress;
};

struct Stats {
    std::int64_t pairs = 0;
};

// Renders job.count pairs from job.first. The first line is a header naming
// the columns (no timing, no host detail: same job, same bytes); then one
// {"i":n,"u":[...],"f":[...]} per pair, u the normalised searchable
// parameters in header order and f the feature_vector (param_predictor.h).
// `cancelled` is set when the sink asked to stop.
bool run_batch(const Job& job, const MonoBuffer& clip, ChainRenderer& renderer, FeatureExtractor& extractor,
               const Sink& sink, Stats& stats, bool& cancelled, std::string& error);

}  // namespace sonora::analyze::render_batch
