// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Stereo Lock's faceplate numbers (docs/plugins/as-stereo-lock.md, plan
// as-stereo-lock sections 5 and 6): what the panel assumes of the processor,
// in one place, and the formulas its meters and crossover ribbon draw with.
// Pure and Qt-free. Reads no audio: the meters are drawn from the floats the
// processor publishes through its telemetry.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui {

constexpr int kStereoLockBands = 6;

// The processor publishes its readings as four curves of six points, one point
// per band (plugins/native/stereo_lock/src/descriptor.cpp, kCurves): the telemetry
// region carries at most 8 meters (api/wire.h kMaxPluginMeters), too few for 24
// readings. Curve ids, in this order; point b is band b. If the processor
// changes them, change them here and nowhere else.
constexpr int kStereoLockBalanceIn = 0;   // dB, positive = right louder, -6..+6
constexpr int kStereoLockBalanceOut = 1;  // dB
constexpr int kStereoLockCorrIn = 2;      // -1..+1
constexpr int kStereoLockCorrOut = 3;     // -1..+1
constexpr int kStereoLockCurves = 4;
const char* stereo_lock_curve_id(int which);

// The parameter ids of the descriptor (descriptor.cpp): mix output threshold
// window attack release x1..x5 and, for bands 1..6, b<n>_balance|max|target|amount.
// This file's bands count from 0; the ids from 1. Bypass is the insert's own switch.
const std::vector<std::string>& stereo_lock_keys();
std::string stereo_lock_band_key(int band, const char* what);  // what: balance, max, target, amount
std::string stereo_lock_xover_key(int marker);                 // marker 0..4 -> "x1".."x5"

// The crossover ribbon: 20 Hz - 20 kHz, log. Marker positions are the
// parameter's own normalised position, ln(f / 40) / ln(450) over 40 Hz - 18 kHz.
constexpr double kStereoLockMinHz = 40.0;
constexpr double kStereoLockMaxHz = 18000.0;
double stereo_lock_hz_of_position(double position);
double stereo_lock_position_of_hz(double hz);
// 1 Hz steps, kept inside the parameter's range and 1/6 octave short of each
// neighbour (a display limit; the processor's own ordering rule wins).
double stereo_lock_marker_hz(double wanted_hz, double lower_neighbour_hz, double upper_neighbour_hz);
std::string stereo_lock_hz_text(double hz);                       // "150 Hz", "2.00 kHz"
std::string stereo_lock_range_text(double low_hz, double high_hz);  // "150-400 Hz", "2-8 kHz"

// The meters.
constexpr double kStereoLockBalanceSpanDb = 6.0;
constexpr double kStereoLockSmoothMs = 100.0;
// A point the processor publishes for "no reading" (band under -90 dBFS, or no
// audio yet): stereo_lock.h kNoReading. Finite, because the telemetry block
// turns a NaN into 0; anything at or below half of it is no reading.
constexpr double kStereoLockNoReading = -1000.0;
// -1..+1 across the trough, clamped; no reading (NaN, Inf, the sentinel) is NaN.
double stereo_lock_balance_fraction(double db);
double stereo_lock_corr_fraction(double rho);
bool stereo_lock_has_reading(double v);
// "in +1.2  out +0.3" / "in 0.36  out 0.52"; "--" with no input reading, and no
// "out" part when it is hidden or has none.
std::string stereo_lock_balance_text(double in, double out, bool show_out);
std::string stereo_lock_corr_text(double in, double out, bool show_out);
// One pole at kStereoLockSmoothMs. A missing reading hides the cursor at once;
// the first reading after it appears where it is, not swept in from the old value.
double stereo_lock_smooth(double shown, double target, double dt_ms);

}  // namespace sonora::ui
