// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hit strip's two seams (spec 7.2) and the hit set the analyzer is
// handed back. Finding the hits of a region is the analyzer's HitExtractor
// (slice D1c); this file reads the region's audio for it and nothing more.
// Playing a hit is the engine's job and has no path from this window yet:
// the preview seam is null until one exists, and the window says so.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "sonora/analyze/hit_features.h"

namespace sonora::ui_tone_match {

// Finds the hits of [start_s, end_s) of the file: false with `error` when the
// region cannot be read or analysed. Runs on a worker thread of the caller.
using HitFinder = std::function<bool(const std::string& path, double start_s, double end_s,
                                     analyze::InstrumentClass cls, analyze::HitMap& out, std::string& error)>;

// Plays the hit at `onset_s` of the file for `window_s`; false with `error`
// when it cannot. Null in a build with no preview path.
using HitPreview = std::function<bool(const std::string& path, double onset_s, double window_s, std::string& error)>;

// A finder over an extractor: reads the region (mono, 48 kHz) and asks it.
HitFinder make_hit_finder(std::shared_ptr<analyze::HitExtractor> extractor);

// Writes `map` as the hit map JSON the analyzer reads with --hits.
bool write_hits_file(const analyze::HitMap& map, const std::string& path, std::string& error);

}  // namespace sonora::ui_tone_match
