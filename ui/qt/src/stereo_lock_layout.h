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

// The processor publishes its readings as four curves, one unit each, the
// series one after the other, six points a series (stereo_lock/src/descriptor_ui.cpp,
// kCurves): the telemetry region has 16 meters and 4 curves (api/wire.h), too
// few for a curve a series. If the processor changes them, change them here
// and nowhere else.
constexpr int kStereoLockBalance = 0;      // dB, positive = right louder; in, out, applied
constexpr int kStereoLockCorrelation = 1;  // -1..+1; in, out
constexpr int kStereoLockWidth = 2;        // dB, side over mid; in, out, applied
constexpr int kStereoLockReduction = 3;    // dB, 0 and up; mid, side
constexpr int kStereoLockCurves = 4;
constexpr int kStereoLockIn = 0, kStereoLockOut = 1, kStereoLockApplied = 2;
constexpr int kStereoLockMid = 0, kStereoLockSide = 1;
const char* stereo_lock_curve_id(int which);
constexpr int stereo_lock_series(int which) {
    return which == kStereoLockBalance || which == kStereoLockWidth ? 3 : 2;
}
constexpr int stereo_lock_point(int series, int band) { return series * kStereoLockBands + band; }

// The parameter ids of the descriptor (descriptor_params.cpp): the global ones,
// x1..x5 and, for bands 1..6, b<n>_ and one of stereo_lock_band_fields().
// This file's bands count from 0; the ids from 1. Bypass is the insert's own switch.
const std::vector<std::string>& stereo_lock_keys();
const std::vector<std::string>& stereo_lock_band_fields();
std::string stereo_lock_band_key(int band, const char* what);
std::string stereo_lock_xover_key(int marker);                 // marker 0..4 -> "x1".."x5"

// "Convert to the new law" (ADR-0388): the positions a band's new controls take
// from the old law's, so the sound moves as little as the two laws allow. The
// old AMOUNT was the least side gain, 1 - amount, so it becomes MAX CUT.
double stereo_lock_converted_attack(double old_position);   // 5-500 ms onto 10-5000 ms
double stereo_lock_converted_release(double old_position);  // 50-5000 ms onto 50-10000 ms
double stereo_lock_converted_range(double amount_position);  // onto 0-18 dB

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
constexpr double kStereoLockWidthMinDb = -30.0;  // side over mid: nearly mono
constexpr double kStereoLockWidthMaxDb = 6.0;    // more side than mid
constexpr double kStereoLockReductionSpanDb = 12.0;
constexpr double kStereoLockSmoothMs = 100.0;
// A point the processor publishes for "no reading" (band under -90 dBFS, or no
// audio yet): stereo_lock.h kNoReading. Finite, because the telemetry block
// turns a NaN into 0; anything at or below half of it is no reading.
constexpr double kStereoLockNoReading = -1000.0;
// -1..+1 across the trough, clamped; no reading (NaN, Inf, the sentinel) is NaN.
double stereo_lock_balance_fraction(double db);
double stereo_lock_corr_fraction(double rho);
double stereo_lock_width_fraction(double db);      // 0..1 across the trough
double stereo_lock_reduction_fraction(double db);  // 0..1
bool stereo_lock_has_reading(double v);
// "in +1.2  out +0.3" / "in 0.36  out 0.52"; "--" with no input reading, and no
// "out" part when it is hidden or has none.
std::string stereo_lock_balance_text(double in, double out, bool show_out);
std::string stereo_lock_corr_text(double in, double out, bool show_out);
std::string stereo_lock_width_text(double in, double out, bool show_out);  // "in -12.0  out -15.1"
std::string stereo_lock_reduction_text(double mid, double side);           // "M -3.2  S -0.0"
// One pole at kStereoLockSmoothMs. A missing reading hides the cursor at once;
// the first reading after it appears where it is, not swept in from the old value.
double stereo_lock_smooth(double shown, double target, double dt_ms);

}  // namespace sonora::ui
