// SPDX-License-Identifier: GPL-3.0-or-later
//
// The drive harness (plan plugins.valve_drive, slice H): what a colour
// processor does to a tone as its drive goes up, measured the same way for
// every plugin so the figures can be compared and barred.
//
//   ALIAS   5 kHz sine at -6 dBFS: the energy in 20 Hz-20 kHz that is not
//           the fundamental or one of its harmonics, in dBc. At 48 kHz the
//           5 kHz tone's 5th harmonic is 25 kHz and folds to 23 kHz, its
//           7th to 13 kHz: every inharmonic component here is a fold.
//   SWEEP   the same at drive 0, +12, +24 and +36 dB.
//   LEVEL   output RMS against input RMS for a 1 kHz tone at -18 dBFS (the
//           reference level), per drive: the level a user hears change.
//
// Nothing here runs on an audio thread; it drives process() through
// measure::render, like every suite.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/measure/measure.h"

namespace sonora::measure {

inline constexpr double kAliasToneHz = 5000.0;
inline constexpr double kAliasLevelDbfs = -6.0;
inline constexpr double kLevelToneHz = 1000.0;
inline constexpr double kLevelDbfs = -18.0;
inline constexpr int kDriveSweepCount = 4;
inline constexpr float kDriveSweepDb[kDriveSweepCount] = {0.0f, 12.0f, 24.0f, 36.0f};
inline constexpr int kHarmonics = 6;  // H2..H7

// What the 32768 samples of a steady tone contain.
struct ToneReading {
    double alias_dbc = 0.0;   // inharmonic energy, 20 Hz-20 kHz, re the fundamental
    double out_dbfs = 0.0;    // the fundamental's level
    double dc_dbfs = 0.0;     // the mean of the window
    double harmonic_dbc[kHarmonics] = {};  // H2..H7; -999 where above 0.49 fs
};

// Spectrum of y[from, from + 32768) (Kaiser window, beta 20). Pure: no
// processor involved, so the metric itself is testable on synthetic input.
ToneReading read_tone(const std::vector<float>& y, std::size_t from, double fs, double f0);

// How a run is set up. `quality` < 0 leaves the processor's own default
// untouched: that is the REAL DEFAULT MODE a new instance opens in.
struct DriveRun {
    Factory make;
    double fs = 48000.0;
    std::vector<std::pair<std::string, float>> base;  // fixed extras (mixbus: threshold 0)
    std::string drive_id = "drive";
    int quality = -1;
};

struct DriveReading {
    ToneReading tone;
    std::uint32_t latency = 0;
};

// The ALIAS measurement at one drive.
DriveReading measure_alias(const DriveRun& run, float drive_db);
// Output RMS minus input RMS, in dB, of the level-match tone at one drive.
double measure_level_gain_db(const DriveRun& run, float drive_db);
// Gain at f_hz of a -60 dBFS tone (small signal: the curve is linear there).
double measure_small_signal_db(const DriveRun& run, float drive_db, double f_hz);

}  // namespace sonora::measure
