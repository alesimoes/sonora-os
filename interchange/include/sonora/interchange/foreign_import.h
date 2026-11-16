// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Opening a foreign session (.ptx, .aaf, .omf, .mid) as a new Sonora session,
// as a library call: the application's File > Import > Session does what
// `sonora-convert import` does without a subprocess. Offline like the rest of
// this module: never against a session an engine has open, never on the audio
// thread. It allocates, reads and writes files, and blocks, so a caller runs
// it on a worker.

#include <functional>
#include <string>
#include <vector>

#include "sonora/interchange/interchange.h"

namespace sonora::interchange {

// One format this build can or cannot read. `available` false means the
// reader is not compiled in: `missing` names the library and `how_to_enable`
// the build option, so the operator is told, never refused silently.
struct FormatSupport {
    std::string extension;  // lower case, with the dot: ".ptx"
    std::string label;      // "Pro Tools session"
    bool available = true;
    std::string missing;
    std::string how_to_enable;
};

// ".ptx", ".aaf", ".omf", ".mid" (".midi" is the same reader as ".mid").
std::vector<FormatSupport> foreign_format_support();
// The entry for `path`'s extension, or nullptr when it is no foreign format.
const FormatSupport* foreign_format_for(const std::vector<FormatSupport>&, const std::string& path);

// What came across, counted from the converted session.
struct ForeignSummary {
    int tracks = 0;
    int clips = 0;
    int clips_with_fades = 0;
    int clips_with_gain = 0;
};

// `stage` is a short phrase; `total` 0 means unknown. Called on the calling
// thread, between the steps and per media file copied.
using ForeignProgress = std::function<void(const std::string& stage, int done, int total)>;

struct ForeignImportResult {
    std::string session_file;  // `dest`, set when the import worked
    ForeignSummary summary;
    ConversionReport report;   // what was dropped or approximated
    std::string error;         // set when it failed
};

// The audio files `in` refers to that are not on disk (searched beside it,
// in Audio Files/ and by name below its folder). Only .ptx and .aaf list any;
// the other formats give an empty list. The import skips these and reports them
// as dropped, so a caller asks the operator first. False with `error` when
// the file cannot be read. Blocking, like import_foreign.
bool scan_foreign_missing_media(const std::string& in, std::vector<std::string>& missing,
                                std::string& error);

// Converts `in` to a new session file at `dest` (the "<name>.sonora" path;
// its folder is created and its media copied into Audio Files/). A reader
// that is not built, an unreadable file or a missing essence file fail with
// `error` naming the cause; nothing throws. A failed import removes the
// folder it created, but only when it did not exist before.
bool import_foreign(const std::string& in, const std::string& dest, ForeignImportResult& out,
                    const ForeignProgress& progress = {});

}  // namespace sonora::interchange
