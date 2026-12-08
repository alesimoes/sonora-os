// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which files of "Audio Files/" and "Rendered/" no reader names (ADR-0358
// §2, §3): the report the operator ticks from. When in doubt a file is
// kept: a symlink, a file being written (".tmp", ".part"), a sidecar whose
// audio file is named, anything the reference set names. A sidecar
// ("<audio file>.<ext>": wraps, analysis) follows its audio file and is
// listed only when that file is not named (rule 5). A tuned copy's
// "<copy>.tune.json" is the sidecar of "<copy>.wav", and the take it names
// as the original is used whenever the copy is (ADR-0360 section 6): an
// unreadable one refuses the scan, naming it.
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

// The original take a tuned copy's sidecar names (ADR-0360 section 6).
class TuneLinkReader {
public:
    virtual ~TuneLinkReader() = default;
    // `sidecar` relative to the session folder; `original` as the session
    // names it. False with `why` when it cannot be read or does not parse.
    virtual bool original_of(const std::string& sidecar, std::string& original,
                             std::string& why) = 0;
};

// Whether `path` is "<an audio file>.<ext>" or "<copy>.tune.json"; `audio`
// is that file.
bool media_sidecar_of(const std::string& path, std::string& audio);

// Without `links` a tune sidecar of a used copy refuses the scan: its
// original cannot be known, and a take is never offered on a guess.
UnusedScan scan_unused_media(const std::string& folder, const std::vector<std::string>& named,
                             FolderLister& lister, SessionFileParser& parser, TakeProbe& probe,
                             TuneLinkReader* links);
UnusedScan scan_unused_media(const std::string& folder, const std::vector<std::string>& named,
                             FolderLister& lister, SessionFileParser& parser, TakeProbe& probe);

}  // namespace sonora
