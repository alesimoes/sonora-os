// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real MixFeatureExtractor (ADR-0315 §2): the bus's loudness (BS.1770,
// common/dsp), long-term spectrum, band dynamics and crest, each track's
// own bands, and the pairwise masking cells. See mb_measure.h for how each
// figure is read.
#pragma once

#include <string>
#include <vector>

#include "mb_spectrogram.h"
#include "sonora/analyze/mix_balance_search.h"

namespace sonora::analyze::mixbalance {

// The bus's own figures; `spec` is its spectrogram, kept for the caller.
bool extract_bus_features(const MonoBuffer& bus, MixFeatures& out, Spectrogram& spec, std::string& error);

class NativeMixFeatureExtractor final : public MixFeatureExtractor {
public:
    bool extract(const std::vector<MixTrackInput>& inputs, const std::vector<MonoBuffer>& tracks, const MonoBuffer& bus,
                 MixFeatures& out, std::string& error) override;
};

}  // namespace sonora::analyze::mixbalance
