// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sonora Finisher Track: the Finisher (sonora/native/finisher.h) for one
// instrument. The operator picks the instrument's profile (Vocal, Electric
// guitar, Acoustic guitar, Bass, Drums, Keys, Strings and pads; data in
// plugins/native/finisher/data/profiles_track.json), or an editor proposes
// one from the measured shape (sonora/finisher/profile.h, suggest_profile).
// Per profile: the spectral target and its band limits, the air a muffled
// take may get, and the compressor's law.
//
// Lighter than the master's: one analysis of the channels' sum, one curve
// for both channels (the image is never touched), a decision every fourth
// hop, no output ceiling. Latency 256 samples at 48 kHz, exact.
//
// Parameters: the first eleven of finisher_params (bypass .. profile), the
// same ids and indices, then `level_match` (ADR-0356). Its telemetry is the
// Finisher's, so an editor turns each track's into a Snapshot and hands them
// to the master's tips (sonora/analyze/finisher_tips.h: make_snapshot,
// make_tips).
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_finisher_track();

}  // namespace sonora::native
