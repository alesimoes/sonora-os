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

// ASSUMPTION, to be confirmed against the processor (plugins/native/stereo_lock/src/stereo_lock.cpp,
// its UiHints tables): band b publishes four floats at index 4b + 0..3 of ONE
// telemetry curve, in this order. A curve and not meters because the telemetry
// region carries at most 8 meters (api/wire.h kMaxPluginMeters) and 4 curves of up
// to 128 points: 24 readings only fit as 24 points of a curve. Its x axis means
// nothing; a NaN point is "no reading". Change these constants here and nowhere
// else if the processor publishes them otherwise.
constexpr const char* kStereoLockTelemetryCurve = "bands";  // CurveDecl::id; 24 points
constexpr int kStereoLockFirstSlot = 0;
constexpr int kStereoLockFloatsPerBand = 4;
constexpr int kStereoLockBalanceIn = 0;   // dB, positive = right louder
constexpr int kStereoLockBalanceOut = 1;  // dB
constexpr int kStereoLockCorrIn = 2;      // -1..+1
constexpr int kStereoLockCorrOut = 3;     // -1..+1

constexpr int stereo_lock_slot(int band, int which) { return kStereoLockFirstSlot + band * kStereoLockFloatsPerBand + which; }

// ASSUMPTION, same file: the parameter ids the descriptor gives its 35 controls
// (bypass is the insert's own switch). Plan section 5 fixes the numeric ids
// and names, not the strings; the band ones are "b<band>_<what>".
const std::vector<std::string>& stereo_lock_keys();
std::string stereo_lock_band_key(int band, const char* what);  // what: balance, max, target, amount
std::string stereo_lock_xover_key(int marker);                 // marker 0..4 -> "xover1".."xover5"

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
// -1..+1 across the trough, clamped; NaN stays NaN (no reading).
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
