// SPDX-License-Identifier: GPL-3.0-or-later
//
// Restore from autosave (ADR-0303): which bytes a restore Load opens, and
// how "Revert to saved" sets the autosave aside. On the control thread (and
// the saver's, for read_session_bytes); everything here allocates and
// touches the filesystem, so nothing is reached from Session::process().
// No path here ever writes the saved session file: only Save and Save As do.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::session_restore {

// The whole of `file`, refused past the session size limit.
bool read_session_bytes(const std::string& file, std::string& bytes, std::string& why);

struct Newer {
    std::string autosave;       // autosave_file_of(the session file)
    std::string bytes;          // what it holds
    uint64_t saved_at_ms = 0;   // its modification time, Unix ms, never 0
    // Set instead of the above when the generation says newer and the clock
    // says older: that autosave, left where it is for the operator.
    std::string outdated;
};

// Whether the autosave of `session_file` is newer than the file: its
// save_generation above the one the file on disk declares, and not written
// before it. A file saved by a writer that did not count (generation 0, the
// mix agent until 2026-12-27) must not lose to an autosave from before that
// save; `out.outdated` names the autosave passed over. An autosave
// that cannot be read or declares none is not newer; neither is one when
// the file itself cannot be read (the plain open then says why).
bool newer_autosave(const std::string& session_file, Newer& out);

// The generation a write of `session_file` declares: one above both the file
// on disk and its autosave, so neither is taken for newer than it.
uint64_t next_save_generation(const std::string& session_file);

// "Revert to saved": the autosave of `session_file`, if there is one, is
// renamed to "<stem>.autosave.<yyyymmdd-hhmmss>.sonora" (the rotated-copy
// name) and its folder synced: set aside, never deleted. `moved` names it,
// empty when there was none. False with `why` when it stayed where it was.
bool set_aside_autosave(const std::string& session_file, long long now_seconds, std::string& moved,
                        std::string& why, bool (*sync_directory)(const std::string&) = nullptr);

}  // namespace sonora::session_restore
