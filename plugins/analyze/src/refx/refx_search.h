// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference FX searcher (ADR-0339 §3, plan ai.reference_fx_analysis §5.3):
// for each effect the descriptors measured and our chain has a processor for
// (modulation -> chorus, width -> imager, reverb -> reverb), fit that
// processor to the measurement by analysis by synthesis, grade the fit
// against the plan's §7 tolerances, cap the grade by the stem's leakage, and
// say in `unreached` what our chain lacks when it falls short. Effects with
// no slot yet (delay, dynamics, EQ) pass through as measured.
//
// The slots are fitted one after the other, each on its own source and with
// an equal share of the render budget: the descriptors of the three effects
// are separable (decay, image, copy), which is why one slot's render needs
// no other slot's processor. Deterministic: same request and seed, same
// result (the wall-clock only ever stops a fit, and `time_s` is the one field
// that reads it). Offline only.
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze {

class RefxCmaSearcher final : public RefxSearcher {
public:
    struct Options {
        // The most renders per stem whatever the request asks (SONORA_DSP_QUICK
        // lowers it, as it does for the tonematch search).
        int max_renders = kRefxStemRenders;
        // Seconds since any fixed moment; null = no wall-clock budget and
        // `time_s` stays 0 (the tests, and a byte-identical report).
        std::function<double()> clock;
    };

    RefxCmaSearcher() = default;
    explicit RefxCmaSearcher(Options o) : opt_(std::move(o)) {}

    bool search(const RefxSearchRequest& request, RefxChainRenderer& renderer,
                const std::vector<RefxDescriptor*>& descriptors, const RunOptions& run, RefxSearchResult& out,
                std::string& error) override;

private:
    Options opt_;
};

// A searcher that lowers every grade of `inner` to Approximate at best: the
// classical separation (no model) is a rough split, so no row may claim
// Matched (plan §5.1). Chain steps and `unreached` pass through.
class RefxCappedSearcher final : public RefxSearcher {
public:
    RefxCappedSearcher(RefxSearcher& inner, std::string reason) : inner_(inner), reason_(std::move(reason)) {}

    bool search(const RefxSearchRequest& request, RefxChainRenderer& renderer,
                const std::vector<RefxDescriptor*>& descriptors, const RunOptions& run, RefxSearchResult& out,
                std::string& error) override;

private:
    RefxSearcher& inner_;
    std::string reason_;
};

}  // namespace sonora::analyze
