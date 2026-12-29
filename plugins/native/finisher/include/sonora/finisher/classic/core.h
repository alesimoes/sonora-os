// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher engine without the host. One fixed-hop grid (Tonal Trim's
// HopScheduler: play equals bounce, whatever the host block), and per hop:
//
//   input hop -> [L/R powers -> balance]            (Master, stereo)
//             -> history, as Mid/Side               (Master, stereo)
//             -> STFT band powers -> decider        (spectral balance)
//                                 -> air shelf      (muffled source)
//                                 -> width offsets  (Side against Mid)
//             -> ONE linear-phase FIR per curve     (Mid and Side, or one)
//             -> balance gains -> compressor -> output hop
//
// The spectral, air and width corrections all end in the same FIR, so the
// phase stays linear and the latency is Tonal Trim's own (hop + taps / 2 +
// look-ahead), whatever is engaged. The analysis and the FIR design are
// spread over a cycle of `Plan::period` hops (config.h).
//
// Real time: prepare() allocates everything; set_params() and process()
// neither allocate, lock, log nor throw. Parameters are taken at the next
// hop boundary.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "sonora/finisher/config.h"
#include "sonora/finisher/hold.h"
#include "sonora/finisher/stages.h"
#include "sonora/rt.h"
#include "sonora/tonaltrim/analyzer.h"
#include "sonora/tonaltrim/decider.h"
#include "sonora/tonaltrim/fir_applier.h"
#include "sonora/tonaltrim/hop_scheduler.h"

namespace sonora::finisher {

class FinisherCore {
public:
    // channels: 1 or 2. Allocates. False for an unsupported rate or layout.
    bool prepare(double rate, std::uint32_t channels, Quality quality, Variant variant);
    void reset() noexcept SONORA_RT;
    void set_params(const Params& p) noexcept SONORA_RT;
    // in may alias out; any number of frames.
    void process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT;
    // Modern's quiet floor (modern/quiet_floor.h), a mean power: an analysis
    // frame under it is not learnt (the corrector reads it as silence) and
    // the compressor's programme level holds under it. 0, Classic's, leaves
    // the frozen behaviour to the bit.
    void set_quiet_floor(double power) noexcept SONORA_RT {
        quiet_floor_ = power;
        dynamics_.set_freeze_power(std::max(power, Dynamics::kFreezePower));
    }
    double quiet_floor() const noexcept { return quiet_floor_; }

    // Analyze and hold (hold.h). Off (follow), the core is as it was.
    Hold& hold() noexcept { return hold_; }
    const Hold& hold() const noexcept { return hold_; }
    // Lands a held correction at once, with the parameters last set: after
    // prepare(), reset() or a restored measurement, so that the first sample
    // out already has it. Nothing to do unless held.
    void land() noexcept SONORA_RT;
    // The held correction's static level compensation, linear.
    double held_level_gain() const noexcept { return held_level_; }

    const Plan& plan() const noexcept { return plan_; }
    // Exact, in samples (the PDC the processor declares).
    std::uint32_t latency() const noexcept { return plan_.geo.latency; }
    std::uint64_t hops() const noexcept { return hops_; }

    // What the FIR applies: the Mid (or only) curve and the Side curve, dB.
    const BandArray& mid_gains() const noexcept { return mid_; }
    const BandArray& side_gains() const noexcept { return side_; }
    // The spectral corrector alone, and its view of the source.
    const tonaltrim::Decider& decider() const noexcept { return decider_; }
    const AirStage& air() const noexcept { return air_; }
    const WidthStage& width() const noexcept { return width_; }
    const BalanceStage& balance() const noexcept { return balance_; }
    Dynamics& dynamics() noexcept { return dynamics_; }
    const Dynamics& dynamics() const noexcept { return dynamics_; }
    const tonaltrim::FirApplier& fir() const noexcept { return fir_; }
    const BandArray& centres() const noexcept { return centres_; }
    const Params& params() const noexcept { return params_; }

private:
    void run_hop() noexcept SONORA_RT;
    void take_params() noexcept SONORA_RT;
    void align_grid() noexcept SONORA_RT;
    void measure_balance() noexcept SONORA_RT;
    void push_history() noexcept SONORA_RT;
    void analyse(std::uint32_t which) noexcept SONORA_RT;
    void decide() noexcept SONORA_RT;
    void use_held() noexcept SONORA_RT;
    void apply_filters() noexcept SONORA_RT;
    void finish_hop() noexcept SONORA_RT;
    double* history(std::uint32_t c) noexcept { return hist_.data() + c * plan_.geo.history; }

    Plan plan_;
    tonaltrim::HopScheduler sched_;
    tonaltrim::Analyzer analyzer_;
    tonaltrim::Decider decider_;
    tonaltrim::FirApplier fir_;
    WidthStage width_;
    AirStage air_;
    BalanceStage balance_;
    Dynamics dynamics_;
    Hold hold_;
    double held_level_ = 1.0;
    BandArray centres_{};
    std::vector<double> hist_;     // channels x history, oldest first
    std::vector<double> scratch_;  // channels x hop
    std::vector<double> mono_;     // analysis_n: the Track variant's summed frame
    std::array<BandArray, 2> power_{};
    BandArray mid_{}, side_{};
    Params params_;
    Params pending_;
    bool has_pending_ = false;
    double prev_gain_l_ = 1.0, prev_gain_r_ = 1.0;
    std::uint64_t hops_ = 0;
    // Exact-zero input samples in a row, capped at the history length: at
    // the cap the history is all zero and nothing before it can be heard.
    std::uint32_t silent_run_ = 0;
    double quiet_floor_ = 0.0;
};

}  // namespace sonora::finisher
