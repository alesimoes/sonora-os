// SPDX-License-Identifier: GPL-3.0-or-later
//
// One slot's fit by analysis by synthesis (ADR-0339 §3, plan §5.3): render a
// source through our processor with candidate parameters, measure the render
// with the same classical descriptor that measured the reference's stem, and
// let CMA-ES (the core of ADR-0309, Hansen 2016) move the parameters until
// the descriptors agree. The first candidate is the descriptors' own
// suggestion, so a cooperative stem needs no generation at all. Deterministic
// for a seed; cancelable between renders. Offline only; allocates.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "refx_slot.h"
#include "sonora/analyze/refx_pipeline.h"

namespace sonora::analyze::refx {

struct FitRequest {
    const Slot* slot = nullptr;
    RefxRole role = RefxRole::Other;
    RefxEffect target;       // the reference's measurement of this effect
    RefxStereo source;       // what is rendered
    double tempo_bpm = 0.0;
    int max_renders = 0;     // at least 1: the starting point is always rendered
    std::uint64_t seed = 0;
    // Seconds left, from an injected clock; null = no wall-clock stop.
    std::function<bool()> out_of_time;
};

struct Fit {
    std::vector<double> values;  // spec order, the processor's units
    std::vector<Term> terms;     // of the best render
    double cost = 0.0;
    int renders = 0;
    bool stopped_for_time = false;
};

// False with `error` on a renderer or descriptor failure, and "cancelled"
// when run.cancel went true. A fit that ends far from the target is a success
// with honest terms.
bool fit_slot(const FitRequest& req, RefxChainRenderer& renderer, RefxDescriptor& descriptor, const RunOptions& run,
              Fit& out, std::string& error);

// The chain step for `values` (spec order), with the slot's fixed parameters.
RefxChainStep step_for(const Slot& slot, RefxRole role, const std::vector<double>& values, bool measuring);

}  // namespace sonora::analyze::refx
