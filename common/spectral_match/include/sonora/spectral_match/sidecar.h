// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two files written beside the matched WAV (ADR-0379 §5): the per-bin gain
// as float32 ("SMGC": magic, version, sample rate, fft size, bins, then the
// bins, little endian) and a one-object JSON sidecar that says where the match
// came from and how it ended. Decoding refuses what it does not understand and
// never clamps. Neutral, no I/O: the caller writes the bytes.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "sonora/spectral_match/filter_design.h"
#include "sonora/spectral_match/gain_curve.h"
#include "sonora/spectral_match/match_loop.h"

namespace sonora::spectral_match {

std::string encode_gain_file(const GainCurve& g);
bool decode_gain_file(const std::string& bytes, GainCurve& out, std::string& why);

struct Sidecar {
    std::string source_wav;       // the bounce that was filtered, as a file name
    std::string matched_wav;      // the result, as a file name
    std::string gain_file;        // the per-bin gain, as a file name
    std::string reference_name;   // as given, a file name
    Phase phase = Phase::Minimum;
    double tolerance_db = 1.5;
    double residual_db = 0.0;     // largest error left on the proposal's curve grid (80 Hz-10 kHz)
    int passes = 0;               // at most kMaxPasses
    bool within_tolerance = false;
    std::size_t clamped_bins = 0;
    double sample_rate = 48000.0;
    std::uint32_t fft_size = kFftSize;
    // Schema 2 (owner, 2026-12-15): the range the loop matched, the floor under
    // which a line was left flat, every line the -24..+12 dB range could not
    // give (asked and held gain; what the source cannot give) and the runs left
    // flat for want of signal.
    double match_low_hz = kMatchLowHz;
    double match_high_hz = kMatchHighHz;
    double floor_db = kSourceFloorDb;
    std::vector<CappedLine> capped;
    std::vector<std::pair<double, double>> floor_runs;
};

// {"schema":"sonora.spectral_match/2", ...}, the per-line lists as parallel
// number arrays ("capped_hz", "capped_requested_db", "capped_achieved_db",
// "floor_low_hz", "floor_high_hz"), numbers as "%.17g" in the C
// locale, strings escaped; decode is strict about keys and types.
std::string encode_sidecar(const Sidecar& s);
bool decode_sidecar(const std::string& json, Sidecar& out, std::string& why);

}  // namespace sonora::spectral_match
