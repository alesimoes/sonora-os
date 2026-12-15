// SPDX-License-Identifier: GPL-3.0-or-later
//
// The target from a reference region (ADR-0379 §3, plan §5): isolate the
// sustained (harmonic) part with the local HPSS split of common/stems, or the
// model's "Other" stem, per channel; then weight the isolated stereo toward
// the side, because sustained distorted guitars in a mix are mostly
// side-panned doubles and the centre is voice, bass and drums leaking through.
// HPSS of a dense mix is an approximation, and the proposal's notes say so.
// Below 150 Hz the target is the guitar's own level (no correction there);
// every other region is clamped to +/-kMaxRebuildTargetDb of it.
// Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "gr_metrics.h"
#include "sonora/analyze/tonematch_report.h"

namespace sonora::analyze::guitar_rebuild {

// Mid and side amplitude weights of the reference as the target sees it.
constexpr double kRefMidWeight = 0.5;
constexpr double kRefSideWeight = 1.5;

// The isolated reference as the target is measured on it (side-weighted), and
// the isolated reference as it is (for the side/mid figures).
bool isolate_reference(const StereoBuffer& region, IsolateMode mode, StereoBuffer& isolated, std::string& error);
StereoBuffer weight_toward_side(const StereoBuffer& in);

// The unclamped measure of the reference: band, mud, harsh and crest from the
// side-weighted signal, side_db from the isolated signal itself.
bool measure_reference(const StereoBuffer& isolated, SignalMeasure& out, std::string& error);

// The target for `current`: the reference measure with the low region kept at
// the guitar's own level and every band_db clamped to +/-kMaxRebuildTargetDb.
// Notes says where a clamp bit.
api::RebuildMeasure target_from_reference(const SignalMeasure& reference, const SignalMeasure& current,
                                          std::vector<std::string>& notes);

}  // namespace sonora::analyze::guitar_rebuild
