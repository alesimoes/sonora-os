// SPDX-License-Identifier: GPL-3.0-or-later
//
// What Guitar Rebuild measures on one signal (ADR-0379 §3). One Welch pass
// over mid and side (Hann, 4096 points, hop 2048, 48 kHz) gives every number
// the window shows, so a guitar, a reference and a rendered result are
// measured by the same code and compared like with like.
//
// - band_db: level of each region, relative to the signal's own integrated
//   (BS.1770 K-weighted) loudness, so two files of different levels compare.
// - side_db: side minus mid power per region.
// - mud index: 200-500 Hz against 1-4 kHz, dB.
// - harsh index: the largest narrow resonance in 2-5 kHz (1/6-octave smoothed
//   power over the one-octave smoothed power, dB) plus the fizz-to-presence
//   ratio (5-9 kHz minus 1.2-3.5 kHz band level, dB).
// - crest: sample peak over RMS, both channels, dB.
// Offline only; allocates.
#pragma once

#include <string>
#include <vector>

#include "gr_audio.h"
#include "sonora/api/guitar_rebuild.h"

namespace sonora::analyze::guitar_rebuild {

constexpr double kMinMeasureFrames = 16384;
constexpr std::size_t kProbePoints = 61;  // log grid, 2-5 kHz
constexpr double kProbeLowHz = 2000.0;
constexpr double kProbeHighHz = 5000.0;
constexpr double kLowMonoHz = 300.0;
// A resonance above this many dB over the smoothed curve is a new peak
// when the guitar did not have it (ADR-0379 §3).
constexpr double kResonanceLimitDb = 4.0;

double probe_hz(std::size_t i);

struct SignalMeasure {
    api::RebuildMeasure m;
    double lufs = -70.0;                  // integrated, BS.1770
    double low_mono_correlation = 1.0;    // below kLowMonoHz, [-1, 1]
    std::vector<double> prominence_db;    // kProbePoints values over probe_hz()
    double resonance_hz = 3300.0;         // where the largest prominence in 2.5-4.5 kHz sits
    double resonance_db = 0.0;            // its prominence
    double max_prominence_db = 0.0;       // the largest over the whole probe grid
};

// False with `error` for audio that is too short, silent or not finite.
bool measure_signal(const StereoBuffer& in, SignalMeasure& out, std::string& error);

}  // namespace sonora::analyze::guitar_rebuild
