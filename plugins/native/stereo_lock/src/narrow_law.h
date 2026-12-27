// SPDX-License-Identifier: GPL-3.0-or-later
//
// The v2 law of AS Stereo Lock (ADR-0388): how much of a measured fault is
// corrected and how the correction travels. Pure functions in dB, so the
// whole travel of STRENGTH and the depths is proportional; the legacy AMOUNT
// was a floor on the side gain and did all its work in the first third.
#pragma once

#include "band_corrector.h"
#include "sonora/rt.h"

namespace sonora::native::stereo_lock {

// soft_deadband with its knee from T to 4T instead of T to 2T, so a
// difference just over IGNORE BELOW is eased in rather than switched.
double wide_deadband(double d, double threshold) noexcept SONORA_RT;

// `v` within +-limit (limit < 0 counts as 0); a NaN is 0.
double clamp_db(double v, double limit) noexcept SONORA_RT;

// Side gain, dB (<= 0), for a needed linear gain k in 0..1.
double narrowing_db(double k_need, double depth, double range_db) noexcept SONORA_RT;

// The target to follow. Once the correction has settled on `held`, a new
// target closer than 0.25 dB is the estimator's own noise and is not
// followed; a return to exactly neutral always is.
double hold_settled(double held, double wanted, double current) noexcept SONORA_RT;

// One control step from `current` to `target`: the attack until the last
// 0.05 dB of a growing correction, the release otherwise. Snaps to exactly
// zero, so an idle band adds exactly nothing.
double glide(double current, double target, const Ballistics& b) noexcept SONORA_RT;

}  // namespace sonora::native::stereo_lock
