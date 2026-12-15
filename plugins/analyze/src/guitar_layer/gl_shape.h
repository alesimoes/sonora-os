// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shaping the clean layer toward a brightness target (ADR-0381 §1.4): a
// 24 dB/octave low-cut, a presence bell (2-5 kHz) and an air shelf (above
// 9 kHz) fitted in a few measure-and-correct passes, then the fizz rule: the
// 5-9 kHz band, in every 1 s window that holds sound, ends at most the
// tolerance above its target, by a static cut there (never a boost). Then
// the level, relative to the guitar's RMS.
//
// Band levels are dB relative to the same signal's 100 Hz-16 kHz power, so
// they measure colour, not loudness. Air sits above the fizz band on purpose:
// a target there cannot fight the fizz ceiling. Offline; allocates.
#pragma once

#include <string>
#include <vector>

#include "gl_audio.h"
#include "sonora/api/guitar_layer.h"

namespace sonora::analyze::guitar_layer {

inline constexpr double kPresenceLowHz = 2000.0, kPresenceHighHz = 5000.0;
inline constexpr double kAirLowHz = 9000.0, kAirHighHz = 16000.0;
inline constexpr double kBroadLowHz = 100.0, kBroadHighHz = 16000.0;
// No reference: the layer sits this much brighter than the guitar (plan §12).
inline constexpr double kDefaultPresenceOverGuitarDb = 2.0;
inline constexpr double kDefaultAirOverGuitarDb = 1.0;
// A 1 s window quieter than this (dBFS, broadband) is not held to the fizz rule.
inline constexpr double kFizzWindowGateDb = -70.0;

struct Bands {
    double presence_db = 0.0, air_db = 0.0, fizz_db = 0.0;
};

struct ShapeTarget {
    double presence_db = 0.0, air_db = 0.0, fizz_db = 0.0;
};

struct ShapeResult {
    double presence_gain_db = 0.0, air_gain_db = 0.0, fizz_cut_db = 0.0;
    Bands after;
    double worst_fizz_db = 0.0;   // the highest window's, relative
    std::vector<std::string> notes;
};

Bands measure_bands(const std::vector<float>& x, double rate);
// The fizz band per 1 s window, relative; windows under the gate are skipped.
std::vector<double> fizz_windows_db(const std::vector<float>& x, double rate);

ShapeTarget layer_target(const Bands& guitar, const Bands* reference, const api::LayerSettings& s);

// Shapes `layer` in place. Its level is not touched here. False, with
// `error`, when 5-9 kHz cannot be held under its ceiling (target + tolerance).
bool shape_layer(std::vector<float>& layer, double rate, const ShapeTarget& t, const api::LayerSettings& s,
                 ShapeResult& out, std::string& error);

// Scales `layer` so its RMS is `level_db` relative to the guitar's; false
// (unchanged) when either is silent.
bool set_level(std::vector<float>& layer, const std::vector<float>& guitar, double level_db);

}  // namespace sonora::analyze::guitar_layer
