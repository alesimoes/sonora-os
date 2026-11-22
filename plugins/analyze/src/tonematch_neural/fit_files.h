// SPDX-License-Identifier: GPL-3.0-or-later
//
// Files around the neural fit: audio in, the trainer's job out, hashes.
// Offline only; allocates.
#pragma once

#include <string>

#include "sonora/analyze/tone_search.h"
#include "sonora/analyze/tonematch_neural.h"
#include "sonora/tonematch/card_tonematch.h"
#include "trainer_runner.h"

namespace sonora::analyze::neural {

// Frames [first_s, last_s) of a WAV summed to mono, at the file's rate;
// last_s <= 0 reads to the end. A part past the file's end is clipped at it,
// except when `strict`: then it is an error (the operator's region must exist).
bool read_mono_region(const std::string& path, double first_s, double last_s, bool strict, MonoBuffer& out,
                      std::string& error);

// A mono float WAV; fails when the file exists (the work folder is fresh).
bool write_mono_wav(const std::string& path, const MonoBuffer& audio, std::string& error);

// sha256 of a file's bytes, streamed; false when it cannot be read.
bool file_sha256(const std::string& path, std::string& hex);
bool read_file(const std::string& path, std::string& bytes);

struct JobSpec {
    sonora::tonematch::Mode mode = sonora::tonematch::Mode::Isolated;
    bool best_budget = false;
    bool good_enough = true;
    bool quick = false;
    double baseline_score = 0.0;
    bool has_pair = false;
};

// The job.json text for `spec`; the audio files it names are the caller's.
std::string job_text(const JobSpec& spec, std::string& error);

}  // namespace sonora::analyze::neural
