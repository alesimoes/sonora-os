// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reference set of Remove Unused Audio (ADR-0358 §2): every media path
// some reader could still bring back. A file is unused only when nothing
// here names it, so the set errs wide: a path too many costs disk space, a
// path too few loses a take.
//
// What names a path:
//   - the open document's source pool, audio and MIDI. The pool is
//     append-only (model.h, SourcePool) and undo never removes a source,
//     so it already holds every clip of every playlist, comp and take lane
//     whatever the track's state, every clip-list entry, and every source
//     an undo or redo step can bring back (§2 rules 1 to 3);
//   - the files the operator chose to leave (settings.left_takes);
//   - every ".sonora" under the session folder except Trash/, parsed: the
//     main file, autosaves, backups, Save-As versions, templates (rule 4).
//     One that does not parse refuses the whole set, naming it;
//   - whatever the caller adds: the take being written or closed, the
//     orphan offer not yet answered (rule 6).
//
// Pure: the folder is read through FolderLister and SessionFileParser, so
// tests use fakes. The control thread's; never the audio thread's.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/model/model.h"

namespace sonora {

// The media folders whose files may be candidates (§2 rule 8).
inline constexpr const char* kMediaAudioDir = "Audio Files";
inline constexpr const char* kMediaRenderedDir = "Rendered";
// The session trash, never scanned (§2 rule 8); kAgentTrashDir's folder.
inline constexpr const char* kSessionTrashDir = "Trash";

struct MediaFile {
    std::string path;   // relative to the session folder, '/'-separated
    uint64_t bytes = 0;
    int64_t modified_ns = 0;
    // A regular file, reached through no symlink: the only kind ever moved.
    bool plain = true;
};

// Why a folder could not be listed: the folder, relative ("." for the
// session folder itself), and the system's words.
struct ListFailure {
    std::string path;
    std::string why;
};

class FolderLister {
public:
    virtual ~FolderLister() = default;
    // Every file under "Audio Files/" and "Rendered/", at any depth,
    // without walking into a symlinked folder. False, with `failed`, when
    // a folder that exists cannot be listed.
    virtual bool media_files(std::vector<MediaFile>& out, ListFailure& failed) = 0;
    // Every "*.sonora" under the session folder, Trash/ excepted, relative.
    virtual bool session_files(std::vector<std::string>& out, ListFailure& failed) = 0;
};

class SessionFileParser {
public:
    virtual ~SessionFileParser() = default;
    // Appends the media paths the session file `path` (relative) names.
    // False, with `why`, when it cannot be read or does not parse.
    virtual bool media_paths(const std::string& path, std::vector<std::string>& out,
                             std::string& why) = 0;
};

// The comparison key of a path: '/'-separated, ".", empty parts and ".."
// resolved, ASCII folded to lower case. Folded because the stick's data
// partition may be exFAT, where "Take.wav" and "take.wav" are one file.
std::string media_key(std::string_view path);

struct ReferenceSet {
    std::set<std::string> keys;   // media_key() of every path named
    // Set when a session file did not parse or the folder could not be
    // listed: nothing may then be called unused.
    bool refused = false;
    std::string refused_file;   // relative to the session folder
    std::string why;

    bool uses(std::string_view path) const;
};

// The paths `document` names: its sources, MIDI sources and left takes.
void document_media_paths(const model::Snapshot& document, std::vector<std::string>& out);

// The set from `named` (the document's paths and the caller's in-flight
// ones) and every session file the lister finds. `folder` is the session
// folder: a named absolute path inside it counts by its relative part.
ReferenceSet build_reference_set(const std::string& folder, const std::vector<std::string>& named,
                                 FolderLister& lister, SessionFileParser& parser);

}  // namespace sonora
