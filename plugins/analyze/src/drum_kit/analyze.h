// SPDX-License-Identifier: GPL-3.0-or-later
//
// A file into a sonora.drum_hits/1 document (plan §3.4 `analyze`): separate
// when asked, find the hits, score them, and offer the best single hits first
// (the owner preferred one good hit to an average; the average is listed for
// him to try). Offline only; allocates and writes into `work_dir`.
#pragma once

#include <atomic>
#include <functional>
#include <string>

#include "piece_separator.h"
#include "sonora/drumkit/hit_doc.h"

namespace sonora::analyze::drumkit_extract {

struct AnalyzeRequest {
    std::string path;
    drumkit::SourceKind kind = drumkit::SourceKind::Mix;
    double start_s = 0.0, end_s = 0.0;  // end 0: the whole file
    std::string work_dir;                // stems are kept here for audition and build
    SeparationBackend* separator = nullptr;  // used for a full mix only; needs a "drums" stem
    PieceSeparator* pieces = nullptr;
    const std::atomic<bool>* cancel = nullptr;
    std::function<void(const char* phase)> progress;
};

// False with `error`; "cancelled" when the flag went true.
bool analyze_file(const AnalyzeRequest& request, drumkit::HitDoc& doc, std::string& error);

// Where a piece stem sits beside the drum stem.
std::string piece_path(const std::string& stem_path, drumkit::Drum drum);

}  // namespace sonora::analyze::drumkit_extract
