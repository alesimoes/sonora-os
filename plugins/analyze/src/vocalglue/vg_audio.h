// SPDX-License-Identifier: GPL-3.0-or-later
//
// File plumbing of `sonora-analyze vocalglue` (ADR-0312/0313). Offline: it
// allocates and touches the filesystem. The lead is only ever opened for
// reading here; the writer refuses a path that is the lead's own.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/tone_search.h"

namespace sonora::analyze::vocalglue {

// A WAV summed to mono at the file's own rate: frames [first_s, last_s) when
// last_s > 0, else the whole file. The part asked for must lie in the file.
bool read_mono_file(const std::string& path, double first_s, double last_s, MonoBuffer& out, std::string& error);

// Float32 WAV (no clipping of a summed preview), one or two channels. The
// destination is replaced if it exists (WavWriter itself refuses an existing
// file), unless it is `protect` (the lead): that is an error, never an
// overwrite.
bool write_wav_float(const std::string& path, const std::string& protect, double sample_rate,
                     const std::vector<const std::vector<float>*>& channels, std::string& error);

// True when both paths name the same file on disk (or the same normalised
// path when one does not exist yet).
bool same_file(const std::string& a, const std::string& b);

}  // namespace sonora::analyze::vocalglue
