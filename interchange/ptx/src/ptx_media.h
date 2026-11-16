// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

#include "sonora/interchange/interchange.h"
#include "sonora/interchange/ptx_document.h"

namespace sonora::interchange {

// Copies every source of `doc` into `dest_dir` (created if absent) and
// rewrites its path to the copy. A source is looked up as stored, then under
// `session_dir` and `session_dir/Audio Files`. A missing or unreadable file
// is an error naming it. A file found nowhere is skipped, as Pro Tools does:
// its source and every region that uses it leave `doc` (indices are
// renumbered; tracks left empty stay), and report.dropped gets one "Missing
// audio: NAME (N clips skipped)" line, so nothing is skipped silently. A file
// that exists but cannot be read or copied is an error naming it.
bool copy_ptx_media(PtxDocument& doc, const std::string& session_dir, const std::string& dest_dir,
                    ConversionReport& report, std::string& error);

}  // namespace sonora::interchange
