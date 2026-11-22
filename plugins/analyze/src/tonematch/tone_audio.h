// SPDX-License-Identifier: GPL-3.0-or-later
//
// Audio plumbing shared by the tonematch extractors (ADR-0309 §2): every
// measure is taken on a mono 48 kHz sum at a fixed RMS level, so the same
// signal gives the same numbers whatever file it came from. Offline only.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::tonematch {

constexpr double kAnalysisRate = 48000.0;
// The measures are level-relative (spectrum means removed, harmonics against
// H1, crest as a ratio); the fixed level only keeps the silence gates of the
// pitch tracker and the envelope meaningful.
constexpr double kAnalysisLevelDb = -20.0;

// Frames [first_s, last_s) of a WAV summed to mono at the file's rate
// (last_s <= 0: to the end). Shared by the guitar and drum commands.
bool read_wav_mono(const std::string& path, double first_s, double last_s, MonoBuffer& out, std::string& error);

// Kaiser-windowed sinc, 16 zero crossings a side (offline: cost is not a
// concern, passband flatness is). Copies when the rates already match.
bool resample_mono(const MonoBuffer& in, double rate, MonoBuffer& out, std::string& error);

inline double power_db(double p) { return 10.0 * std::log10(p > 1e-30 ? p : 1e-30); }

// Mean square of x[begin, end).
double mean_square(const std::vector<float>& x, std::size_t begin, std::size_t end);

// Scales to `target_db` RMS. False when the signal is silent or not finite
// (the caller reports it); x is then left alone.
bool normalise_rms(std::vector<float>& x, double target_db);

}  // namespace sonora::analyze::tonematch
