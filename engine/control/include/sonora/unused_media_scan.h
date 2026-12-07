// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which files of "Audio Files/" and "Rendered/" no reader names (ADR-0358
// §2, §3): the report the operator ticks from. When in doubt a file is
// kept: a symlink, a file being written (".tmp", ".part"), a sidecar whose
// audio file is named, anything the reference set names. A sidecar
// ("<audio file>.<ext>": wraps, analysis) follows its audio file and is
// listed only when that file is not named (rule 5).
//
// Pure over FolderLister and SessionFileParser; the control thread's.
#pragma once

#include <string>
#include <vector>

#include "sonora/api/unused_media.h"
#include "sonora/media_references.h"

namespace sonora {

// Whether an unused file of "Audio Files/" is a take this engine recorded
// (its header's Description) or an import. Only asked of unused files.
class TakeProbe {
public:
    virtual ~TakeProbe() = default;
    virtual bool is_take(const std::string& path) = 0;
};

struct UnusedScan {
    // Token 0: the caller gives it one. Refused (UnparsableSession, with
    // `refused_file`) when the reference set was.
    api::UnusedMediaReport report;
    std::string why;   // the refusal's own words, for a log or a test
    // The stat of each listed entry, same order: what a remove checks again.
    std::vector<MediaFile> files;
};

// Whether `path` is "<an audio file>.<ext>"; `audio` is that file.
bool media_sidecar_of(const std::string& path, std::string& audio);

UnusedScan scan_unused_media(const std::string& folder, const std::vector<std::string>& named,
                             FolderLister& lister, SessionFileParser& parser, TakeProbe& probe);

}  // namespace sonora
