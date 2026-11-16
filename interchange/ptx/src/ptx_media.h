// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <vector>

#include "sonora/interchange/interchange.h"
#include "sonora/interchange/ptx_document.h"

namespace sonora::interchange {

// The file for `s`: as stored, under `session_dir`, under `Audio Files/`, then
// by name anywhere below `session_dir`. Empty when it is nowhere.
std::string locate_ptx_source(const PtxAudioSource& s, const std::string& session_dir);

// File names of the sources locate_ptx_source cannot find, without repeats.
std::vector<std::string> missing_ptx_media(const PtxDocument& doc, const std::string& session_dir);

// Copies every source of `doc` into `dest_dir` (created if absent) and
// rewrites its path to the copy. A source is looked up as stored, then under
// `session_dir`, `session_dir/Audio Files` and below `session_dir` by name. A missing or unreadable file
// is an error naming it. A file found nowhere is skipped, as Pro Tools does:
// its source and every region that uses it leave `doc` (indices are
// renumbered; tracks left empty stay), and report.dropped gets one "Missing
// audio: NAME (N clips skipped)" line, so nothing is skipped silently. A file
// that exists but cannot be read or copied is an error naming it.
bool copy_ptx_media(PtxDocument& doc, const std::string& session_dir, const std::string& dest_dir,
                    ConversionReport& report, std::string& error);

}  // namespace sonora::interchange
