// SPDX-License-Identifier: GPL-3.0-or-later
//
// The offline spectral match of the guitar bounce (ADR-0379 §5, §6): a closed
// loop of at most 50 passes. Each pass filters the bounce with the per-bin gain
// curve (common/spectral_match), feeds the layers from the result through the
// real AS EQ, AS Saturator and AS Imager (the engine feeds them from the new
// track the same way), sums, measures, and moves the curve by what is still
// missing, with a broadband trim that keeps the integrated loudness where it
// was. Stops when every point is within the tolerance, or the passes, or the
// filter's range (-24..+12 dB) are spent. The bell chain is only a preview of
// the curve made afterwards. Offline only; allocates.
#pragma once

#include <atomic>
#include <string>
#include <utility>
#include <vector>

#include "gr_audio.h"
#include "sonora/api/guitar_rebuild.h"
#include "sonora/spectral_match/filter_design.h"
#include "sonora/spectral_match/match_loop.h"

namespace sonora::analyze::guitar_rebuild {

struct MatchSettings {
    int max_passes = spectral_match::kMaxPasses;
    double tolerance_db = api::kDefaultRebuildToleranceDb;
    spectral_match::Phase phase = spectral_match::Phase::Minimum;
    // The mud and harsh indices the result may not pass (the proposal's targets plus
    // a margin): the loop tightens its own tolerance until they hold.
    double mud_limit_db = 1e9;
    double harsh_limit_db = 1e9;
    const std::atomic<bool>* cancel = nullptr;
};

struct MatchOutcome {
    spectral_match::GainCurve gain;
    int passes = 0;                       // renders made, at least 1
    api::RebuildStop stop = api::RebuildStop::PrecisionExhausted;
    std::size_t clamped = 0;              // bins at the filter's limits in the last update
    double max_error_db = 0.0;            // loop metric, 25 Hz-16 kHz live lines, level aligned
    // The kept pass's lines the -24..+12 dB range could not give, with the gain
    // each asked for, and the runs under the source floor left flat.
    std::vector<spectral_match::CappedLine> capped;
    std::vector<std::pair<double, double>> floor_runs;
    StereoBuffer result;                  // the excerpt after filter and layers
};

// `deviation_bins`: target minus current per FFT bin of the spectral match
// (gr_wide.h bins_from_curve), 25 Hz-16 kHz. The excerpt must be at least
// 131072 frames. False with `error` for a failure;
// true with `cancelled` when the flag went up.
bool run_match(const StereoBuffer& excerpt, const std::vector<api::RebuildLayer>& layers,
               const std::vector<double>& deviation_bins, const MatchSettings& s, MatchOutcome& out, bool& cancelled,
               std::string& error);

// The filter alone, on both channels, latency removed.
bool filter_stereo(const spectral_match::GainCurve& g, spectral_match::Phase phase, const StereoBuffer& in,
                   StereoBuffer& out, std::string& error);

}  // namespace sonora::analyze::guitar_rebuild
