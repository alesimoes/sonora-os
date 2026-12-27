// SPDX-License-Identifier: GPL-3.0-or-later
//
// A recording as Tonal Trim's reference: decoded with common/audiofile and
// measured by the Match engine's own analysis, so the target is the same
// kind of measurement the engine compares it with (the same STFT, the same
// max(1/48 octave, 20 Hz) smoothing, the same grid: match_engine.h). Control
// thread only: it opens a file, allocates, and runs for a second or two on a
// long recording. Its own library (sonora_native_tonaltrim_file), because
// common/audiofile is not in the neutral build; the processor itself needs
// nothing but the standard library and takes this as a function pointer.
//
// What is read: WAV (BWF, RF64) and MP3, which is what common/audiofile
// decodes. AIFF and FLAC are not: there is no decoder for them in the tree.
#pragma once

#include <string>
#include <vector>

namespace sonora::native {

// The extensions offered to a file chooser for the above ("wav,wave,...").
extern const char kTonalTrimReferenceExtensions[];

// The form TonalTrimReferenceReader takes (tonaltrim.h). The recording is
// summed to mono (the engine's own linked analysis), at least 10 s long, and
// at most 120 s of it are measured: a longer one is read in twelve equal
// stretches spread over its whole length, so a 6-minute song costs what a
// 2-minute one does and its intro does not stand for all of it. `hz` and
// `db` are the engine's grid (80 Hz .. 6 kHz, 1/96 octave) and its
// level-matched measurement, the level per frequency bin.
bool read_tonaltrim_reference(const std::string& path, std::vector<double>& hz, std::vector<double>& db,
                              std::string& error);

// make_tonaltrim_plugin() (tonaltrim.h) is defined with it.

}  // namespace sonora::native
