// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Seat search space (ADR-0312 §3, plan §1 panel A): every value the
// search may move, its range, and the chain those values make. One value per
// dimension, in its own unit; the unit box [0,1] the CMA-ES walks maps to it
// (log for a frequency). The chain it builds is what is rendered and what is
// proposed, the same object, so a value the search saw is a value the
// operator reads.
//
// The level control is the compressor's make-up (after the compression, so
// the dynamics move does not undo it). Thresholds are written relative to the
// vocal's own voiced RMS, because an absolute dB threshold means nothing
// across takes recorded at different gains; the proposal carries the absolute
// number. A step that would change nothing (a de-esser that never triggers, a
// saturator at zero drive) is left out: no inert clutter on the strip.
// Offline only; allocates.
#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "sonora/analyze/vocal_glue_proposal.h"

namespace sonora::analyze::vocalglue {

enum SeatDim : int {
    kDimLevel,     // compressor make-up, dB: where the vocal sits against the bed
    kDimHpf,       // eq high-pass, Hz
    kDimLowFreq,   // eq bell 1 (body / mud), Hz
    kDimLowGain,   // dB
    kDimPresFreq,  // eq bell 2 (presence), Hz
    kDimPresGain,  // dB
    kDimAirGain,   // eq high shelf at 10 kHz, dB
    kDimDeessThr,  // de-esser threshold, dB re the vocal's voiced RMS
    kDimCompThr,   // compressor threshold, dB re the vocal's voiced RMS
    kDimCompRatio,
    kDimSatDrive,  // dB
    kDimVbDepth,   // vocal_balance depth, %
    kDimRevSend,   // dB
    kDimRevDecay,  // s, at most 1.2 (the plan's RT60 ceiling)
    kDimRevPre,    // ms
    kDimDlySend,   // dB
    kDimDlyTime,   // ms, a slap
    kDimCutFreq,   // the complementary cut on the bed, Hz (shared by its tracks)
    kDimCutGain1,  // dB, -3..0 (kMaxBedCutDb)
    kDimCutGain2,
    kDimCutGain3,
    kDimDuckThr,   // ducking compressor threshold, dB re the bed's own RMS
    kSeatDims
};

using SeatPoint = std::array<double, kSeatDims>;

struct SeatSpaceOptions {
    std::size_t cut_tracks = 0;   // how many bed tracks may take a cut, 0..3
    bool ducking = false;         // off by default (plan §12)
    std::string duck_bus;         // the bus the ducking compressor sits on
    double vocal_rms_db = -20.0;  // the raw vocal's voiced RMS, dBFS
    double bed_rms_db = -20.0;    // the bed's RMS, dBFS (the ducking threshold's reference)
};

class SeatSpace {
public:
    explicit SeatSpace(SeatSpaceOptions options);

    const SeatSpaceOptions& options() const { return o_; }
    // The dimensions the search moves, in order.
    const std::vector<int>& active() const { return active_; }
    // The values a step takes before the search moves anything.
    SeatPoint seed() const;

    // Unit box <-> values, for the active dimensions only.
    std::vector<double> encode(const SeatPoint& pt) const;
    SeatPoint decode(const std::vector<double>& unit, const SeatPoint& base) const;
    static double lo(int dim);
    static double hi(int dim);

    // The vocal's own steps, in signal order, without the inert ones.
    std::vector<ProposalStep> vocal_steps(const SeatPoint& v) const;
    ProposalStep reverb_step(const SeatPoint& v) const;  // NewAux "reverb", with its send
    ProposalStep delay_step(const SeatPoint& v) const;   // NewAux "delay"
    ProposalStep duck_step(const SeatPoint& v) const;    // Bus, the ducking compressor
    // The `eq` bell a cut on bed track `i` is.
    ProposalStep cut_step(const SeatPoint& v, std::size_t i) const;
    // The cuts as the proposal states them (a cut under 0.25 dB is no cut).
    std::vector<BedCut> cuts(const SeatPoint& v, const std::vector<std::string>& track_ids) const;

    // Everything: vocal steps, the two sends, the ducking step when asked.
    ChainProposal chain(const SeatPoint& v) const;

private:
    SeatSpaceOptions o_;
    std::vector<int> active_;
};

constexpr const char* kReverbLabel = "reverb";
constexpr const char* kDelayLabel = "delay";
constexpr double kSaturatorEcoQuality = 0.0;  // 2x: a vocal at low drive aliases far below hearing

}  // namespace sonora::analyze::vocalglue
