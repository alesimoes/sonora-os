// SPDX-License-Identifier: GPL-3.0-or-later
//
// What `measure`, `compare` and `role-profile` share (plan finisher.role_rack,
// A1): reading an audio file whole into the measurer's AudioView, the
// `--section t0:t1[,t0:t1...]` option, and the JSON on stdout. Files are
// decoded here, in the app; the library only ever sees an AudioView.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/measure/measure.h"

namespace sonora::analyze::app {

struct LoadedAudio {
    std::vector<float> samples;   // interleaved
    measure::AudioView view;
};

// WAV/BWF/RF64 or MP3 by its bytes. On failure `error` says why.
bool load_audio(const std::string& path, LoadedAudio& out, std::string& error);

// "10:20,30.5:40" -> two windows in seconds. Refuses anything else
// (a negative, an inverted or a missing end) with the reason.
bool parse_sections(const std::string& text, std::vector<measure::Section>& out,
                    std::string& error);

// The last path component, the default label of a report.
std::string label_of(const std::string& path);

// A MeasureRequest over a loaded file (the audio stays owned by `audio`).
measure::MeasureRequest request_of(const LoadedAudio& audio, const std::string& source,
                                   const std::vector<measure::Section>& sections);

// The report as canonical JSON on stdout (exit 0), or the refusal on stderr (exit 1).
int print_report(const measure::MeasureReport& report);

int usage_error(const char* usage, const std::string& why);

}  // namespace sonora::analyze::app
