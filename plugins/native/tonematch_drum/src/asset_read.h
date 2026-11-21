// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reading a Timbre session asset (ADR-0323 §2, ADR-0325 §3): the file's
// bytes are hashed and must equal the content address before they are
// parsed; the architecture must be the one the state (or, for eco, the
// plan) names. Control threads only: file I/O and allocation, standard
// C++17 (ADR-0008 §1). Nothing here is reachable from a process().
#pragma once

#include <memory>
#include <string>

#include "sonora/ampcab/nam_file.h"
#include "sonora/tonematch/model_asset.h"

namespace sonora::native::tonematch_drum {

struct TimbreFiles {
    std::shared_ptr<const ampcab::NamModel> feather;  // the fitted model
    std::shared_ptr<const ampcab::NamModel> eco;      // null when none or unreadable
};

// A feather Timbre file is a few hundred KiB; this cap refuses a hostile
// or wrong file from its size before reading it.
constexpr std::size_t kMaxTimbreBytes = 8u << 20;

// From a saved state's asset, under `session_dir`. False with `error` (one
// sentence naming the file) when the model is missing, too big, not its
// sha256, not a NAM file the kernels run, or not the stated architecture.
// An eco variant that cannot be read is dropped, not fatal: the model plays.
bool read_timbre_asset(const ::sonora::tonematch::ToneModelAsset& asset, const std::string& session_dir,
                       TimbreFiles& out, std::string& error);

// From the file slot's absolute `<sha256>.nam` path; the eco variant is
// found from the card beside it (`<sha256>.card.json`, "tonematch" block's
// eco_variant_sha256) when there is one.
bool read_timbre_file(const std::string& nam_path, TimbreFiles& out, std::string& error);

}  // namespace sonora::native::tonematch_drum
