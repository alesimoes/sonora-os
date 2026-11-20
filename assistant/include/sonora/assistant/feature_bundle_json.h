// SPDX-License-Identifier: GPL-3.0-or-later
//
// The FeatureBundle as JSON text (ADR-0307 §2): what the engine's
// mix.features reply carries and what the interface reads back before it
// builds a Claude request. The engine emits these keys from engine/control
// without linking assistant/; assistant/tests/data/bundle.json is the
// golden file both sides are pinned to, so a key renamed on one side fails
// a test instead of reaching Claude as a hole.
//
// Keys, in canonical order (json::write, built in this order):
//   base_revision, sample_rate, intent, mix{measurements},
//   tracks[{id, name, channels, gain_db, pan, muted, inserts[], sends[{id,
//   bus, level_db, pre_fader}], measurements{}}], buses[{id, name, gain_db,
//   inserts[]}]
//   measurements: measured, integrated_lufs, true_peak_dbtp,
//   loudness_range_lu, crest_db, correlation, band_db[kBands]
// Numbers are written as float (number_float), as request.h's body is.
//
// A key the decoder does not know is refused: a field added to the bundle
// is a privacy decision (feature_bundle.h), never a silent extra.
// Not on the audio thread: everything here allocates.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "sonora/assistant/feature_bundle.h"

namespace sonora::assistant {

inline constexpr std::size_t kMaxBundleTracks = 1024;
inline constexpr std::size_t kMaxBundleBuses = 256;
inline constexpr std::size_t kMaxBundleInserts = 64;
inline constexpr std::size_t kMaxBundleSends = 64;

// False, with `error`, on a name that is not UTF-8 or a non-finite number.
bool encode_bundle_json(const FeatureBundle& bundle, std::string& out, std::string& error);
// False, with `error`, on text that is not JSON, a missing or unknown key,
// a value of the wrong type, an id or channel count out of range, band_db
// not exactly kBands long, or more entries than the caps.
bool decode_bundle_json(std::string_view text, FeatureBundle& out, std::string& error);

}  // namespace sonora::assistant
