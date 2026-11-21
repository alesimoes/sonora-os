// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tonal Trim engine without the host (ADR-0333): the fixed hop grid,
// the STFT analysis, the decider(s) and the FIR applier, wired for mono,
// linked stereo or M/S. The SDK processor (plan slice B) owns one of these
// and forwards prepare/process/parameters to it.
//
// Real time: prepare() allocates everything; set_params() and process()
// neither allocate, lock, log nor throw. A parameter set between two blocks
// takes effect at the next hop boundary, never inside a hop, so the output
// stays a function of (input stream, parameter stream quantised to hops).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "sonora/rt.h"
#include "sonora/tonaltrim/analyzer.h"
#include "sonora/tonaltrim/config.h"
#include "sonora/tonaltrim/decider.h"
#include "sonora/tonaltrim/fir_applier.h"
#include "sonora/tonaltrim/hop_scheduler.h"

namespace sonora::tonaltrim {

class TonalTrimCore {
public:
    // channels: 1 or 2. Allocates. False for an unsupported rate or layout.
    bool prepare(double rate, std::uint32_t channels, Quality quality);
    void reset() noexcept SONORA_RT;

    // Taken at the next hop boundary; sanitized (non-finite or out-of-range
    // fields cannot lift the 3 dB ceiling).
    void set_params(const Params& p) noexcept SONORA_RT;
    // in may alias out. Any frames count; max_frames is not needed since
    // nothing is sized by the host block.
    void process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT;

    const Geometry& geometry() const noexcept { return geo_; }
    // Exact, in samples, at every rate and quality (the PDC the processor
    // declares; tests/test_determinism.cpp checks it against an impulse).
    std::uint32_t latency() const noexcept { return geo_.latency; }
    // Slot 0: the linked curve, or Mid; slot 1: Side (M/S only).
    const std::array<double, kBands>& gains(std::uint32_t slot) const noexcept {
        return deciders_[slot].gains();
    }
    const std::array<double, kBands>& excess(std::uint32_t slot) const noexcept {
        return deciders_[slot].excess();
    }
    const std::array<double, kBands>& targets(std::uint32_t slot) const noexcept {
        return deciders_[slot].targets();
    }
    const Decider& decider(std::uint32_t slot) const noexcept { return deciders_[slot]; }
    const Analyzer& analyzer() const noexcept { return analyzer_; }
    std::uint64_t hops() const noexcept { return hops_; }
    bool mid_side() const noexcept { return mid_side_; }

private:
    void run_hop() noexcept SONORA_RT;
    void take_params() noexcept SONORA_RT;
    void push_history() noexcept SONORA_RT;
    void analyse_and_decide() noexcept SONORA_RT;
    void apply_filters() noexcept SONORA_RT;
    double* history(std::uint32_t c) noexcept { return hist_.data() + c * geo_.history; }

    Geometry geo_;
    std::uint32_t channels_ = 0;
    HopScheduler sched_;
    Analyzer analyzer_;
    std::array<Decider, kMaxSlots> deciders_;
    FirApplier fir_;
    std::vector<double> hist_;   // channels x history, oldest first
    std::vector<double> scratch_;  // channels x hop
    std::array<std::array<double, kBands>, kMaxSlots> power_{};
    Params params_;
    Params pending_;
    bool has_pending_ = false;
    bool mid_side_ = false;
    std::uint64_t hops_ = 0;
};

}  // namespace sonora::tonaltrim
