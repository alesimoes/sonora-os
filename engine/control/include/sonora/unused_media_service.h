// SPDX-License-Identifier: GPL-3.0-or-later
//
// The six commands of Remove Unused Audio (ADR-0358, api/unused_media.h):
// scan, page, remove, and the session trash's list, restore and purge.
//
// A scan keeps its report under a fresh token, bound to the session open
// (the server's load generation and folder) and the document revision. A
// remove is refused stale_token when any of those moved, and scans again
// before it renames anything: every ticked file must still be unused, with
// the size and time it was listed with. One remove spends the token.
//
// The server's state comes in through UnusedMediaDeps, so tests drive it
// over a temporary folder without a server. The control thread's; nothing
// here is reached from Session::process().
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/unused_media.h"
#include "sonora/model/model.h"
#include "sonora/session_trash.h"
#include "sonora/unused_media_scan.h"

namespace sonora {

struct UnusedMediaDeps {
    std::function<std::string()> folder;                 // the open session's; empty: none
    std::function<model::Snapshot()> document;
    std::function<uint64_t()> generation;                // bumped by every session open
    std::function<bool()> recording;                     // a take open, asked for or closing
    std::function<bool()> busy;                          // a save, render or close pending
    // Files a reader may still claim that no source names yet: the orphan
    // offer not yet answered (§2 rule 6).
    std::function<std::vector<std::string>()> pending_paths;
};

class UnusedMediaService {
public:
    explicit UnusedMediaService(UnusedMediaDeps deps, SessionTrash::Clock clock = {});

    // Whether `command` is one of the six. Then `ok` and `text`: the Ok
    // reply's text, or the Failed reply's encoded refusal.
    bool handle(const std::string& command, const std::string& argument, bool& ok,
                std::string& text);

    static bool is_command(const std::string& command);

private:
    struct Kept {
        api::UnusedMediaReport report;
        std::vector<MediaFile> files;
        std::string folder;
        uint64_t generation = 0;
        uint64_t revision = 0;
    };

    UnusedMediaDeps deps_;
    SessionTrash trash_;
    Kept kept_;   // token 0: none
    uint64_t next_token_;
    // Set by handle() for a scan, a remove or a restore: a writer outside
    // the engine (session_writers.h) has files in Audio Files no source
    // names yet.
    bool writers_busy_ = false;

    UnusedScan scan_now(const std::string& folder);
    std::string scan(bool& ok);
    std::string page(const std::string& argument, bool& ok);
    std::string remove(const std::string& argument, bool& ok);
    std::string list(bool& ok);
    std::string restore(const std::string& argument, bool& ok);
    std::string purge(const std::string& argument, bool& ok);
    // A refusal for restore and purge, or None.
    api::UnusedMediaRefusal state_refusal() const;
    std::string list_after(const api::UnusedMediaRefusalInfo& r, const std::string& folder, bool& ok);
};

}  // namespace sonora
