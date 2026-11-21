// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the window needs to know about a reference file before the analyzer
// runs: whether it opens as audio, its length and rate, a min/max overview
// to draw, a loudness-per-block map (for the suggested region and the
// silent-region check). Read once, on a worker thread of the caller, never
// on the audio thread. The file name is echoed verbatim and never parsed.
#pragma once

#include <string>
#include <vector>

namespace sonora::ui_tone_match {

struct ReferenceInfo {
    std::string path;
    std::string name;   // the file name as given, verbatim
    bool ok = false;    // opens as audio
    std::string error;
    double length_s = 0.0;
    double sample_rate = 0.0;
    std::vector<float> min_peaks;  // overview columns, -1..0
    std::vector<float> max_peaks;  // 0..1
    // Mean-square energy of each block of kBlockSeconds, mono mix.
    std::vector<double> block_energy;
};

constexpr double kBlockSeconds = 0.1;
constexpr int kOverviewColumns = 1024;
constexpr double kSuggestSeconds = 20.0;
// Below this RMS (about -100 dBFS) a region has no signal.
constexpr double kSilentRms = 1e-5;

// Reads `path` (whatever the audio reader opens; the analyzer's reader is
// the same one). ok = false with `error` when it cannot be read as audio.
ReferenceInfo probe_reference(const std::string& path);

// The start of the loudest `length_s` window (block resolution); 0 when the
// file is not longer than it.
double suggest_region_start(const ReferenceInfo& info, double length_s);

// True when the region [start, end) has no signal.
bool region_is_silent(const ReferenceInfo& info, double start_s, double end_s);

}  // namespace sonora::ui_tone_match
