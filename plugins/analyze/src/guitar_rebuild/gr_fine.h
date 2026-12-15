// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fine frequency detail (owner, 2026-12-15): the long-term spectrum at 1/96
// octave, 80 Hz-10 kHz, from averaged 65536-point Welch frames at 48 kHz (bin
// 0.732 Hz; a 1/96-octave band holds a whole bin from 101 Hz up, and below that
// the band's level is read between its two neighbouring bins, so the figure
// there is bin-limited, not finer). Each band carries the standard error of its
// estimate (4.34 / sqrt(independent bins averaged), dB). Reference and guitar are measured by the
// same code, level-normalised to their own integrated loudness.
//
// The correction is a closed loop: fit bells to the deviation greedily from the
// largest (Q 0.7-10, the contract's range; AS EQ itself goes to Q 18, a bell
// 0.08 octave wide), chained over AS EQ inserts of four bells each, render,
// measure again. Judged on the deviation smoothed over seven bands (1/14
// octave, about what a Q 10 bell can follow); the raw 1/96-octave residual is
// reported next to it, and runs of it that no bell can follow are counted.
// Offline only; allocates.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "gr_audio.h"
#include "sonora/api/guitar_rebuild.h"

namespace sonora::analyze::guitar_rebuild {

constexpr int kFinePerOctave = 96;
constexpr double kFineLowHz = 80.0;
constexpr double kFineHighHz = 10000.0;
constexpr double kFineTaperLowHz = 90.0;     // the deviation comes in from here (gr_curves.h), full by 130 Hz
constexpr double kFineCorrectLowHz = 150.0;  // below it the target is the guitar's own level
constexpr std::uint32_t kFineFft = 65536;
constexpr double kFineBinHz = kRate / double(kFineFft);
constexpr std::size_t kFineSmoothHalf = 3;   // smoothing window: 2 * 3 + 1 bands
constexpr double kFineTolDb = 1.5;           // the smoothed residual, every band
constexpr double kFineDeadDb = 50.0;
constexpr double kFineAimDb = 1.0;           // what the fit aims inside it
constexpr std::size_t kFineMaxBells = 32;    // eight AS EQ inserts
constexpr std::size_t kBellsPerInsert = 4;
constexpr double kFineMinFrames = 2.0 * kFineFft;

struct FineCurve {
    std::vector<double> hz;  // band centres
    std::vector<double> db;  // level per band relative to the signal's loudness
    std::vector<char> live;        // target only: bands with signal in both curves (the rest are left alone)
    std::vector<double> noise_db;  // standard error of each band's level
    std::size_t frames = 0;        // Welch frames averaged
    double lufs = -70.0;
};

std::size_t fine_bands();
double fine_hz(std::size_t i);

// `weight_side`: the reference's side-leaning weight (gr_reference.h).
bool measure_fine(const StereoBuffer& in, bool weight_side, FineCurve& out, std::string& error);

// The same measure on any 1/96-octave grid from `low_hz` (gr_wide.h measures
// the spectral match's 25 Hz-16 kHz on it).
std::size_t grid_bands(double low_hz, double high_hz);
bool measure_curve(const StereoBuffer& in, bool weight_side, double low_hz, double high_hz, FineCurve& out, std::string& error);

// The target curve: reference level per band, clamped to +/-kMaxRebuildTargetDb
// of the guitar's, and the guitar's own below kFineTaperLowHz and where either
// curve is more than kFineDeadDb under its own peak (no signal to match there).
FineCurve fine_target(const FineCurve& reference, const FineCurve& current);

// Peaking response, dB, of the analog prototype (Orfanidis 1997; the same as
// the native AS EQ's bell before warping).
double bell_response_db(double hz, double f0, double gain_db, double q);
double eq_curve_db(const std::vector<api::RebuildEqBand>& bells, double hz);

struct FineEq {
    std::vector<api::RebuildEqBand> bells;
    std::vector<double> residual_db;  // desired minus the bells, per band
    double max_smoothed_db = 0.0;     // over bands at or above kFineCorrectLowHz
    double max_raw_db = 0.0;
    double worst_hz = 0.0;            // where the smoothed residual is largest
    int unresolved_runs = 0;          // runs of raw residual over kFineTolDb that no bell here follows
    double unresolved_min_octaves = 0.0;  // narrowest such run
    std::size_t inserts() const { return (bells.size() + kBellsPerInsert - 1) / kBellsPerInsert; }
};

// Greedy fit of `desired_db` (per band); bands where `live` is 0 are not fitted. Stops when every smoothed residual is
// within `aim_db` or `max_bells` is used.
FineEq fit_fine_eq(const std::vector<double>& desired_db, std::size_t max_bells, double aim_db,
                   const std::vector<char>* live = nullptr);

// Fills max_smoothed_db, max_raw_db, worst_hz and the unresolved runs of
// `r.residual_db` (the bells are left alone): the stats of a measured residual.
void summarise_fine(FineEq& r);

// A copy with every band's level smoothed over seven bands (1/14 octave), the
// resolution the estimate can honestly claim; the live mask is kept.
FineCurve smooth_curve(const FineCurve& c);

// Per-band smoothed residual (7-band mean), for the check and the report.
std::vector<double> smooth_fine(const std::vector<double>& v);

}  // namespace sonora::analyze::guitar_rebuild
