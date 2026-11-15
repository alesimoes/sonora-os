// SPDX-License-Identifier: GPL-3.0-or-later
//
// The default record folder (ADR-0204 amendment of 2026-11-15, protocol 76):
// where a new session's own folder is made, so its takes are recorded there.
// An open session keeps the folder it has; nothing here moves a take.
// Control thread and start-up only: it makes folders and writes a probe
// file. The audio thread never sees it: the disk thread writes into the
// session's folder, whichever root that folder was made in.
#pragma once

#include <string>

namespace sonora {

// Whether new sessions can be made in `folder`: an absolute folder that
// exists, or whose parent exists so that only it is made (never the missing
// folders above it: an unplugged drive's mount point must not take the
// takes), and in which a file can be created (a probe, made and removed).
// False, with `why` naming the folder and the cause.
bool check_record_folder(const std::string& folder, std::string& why);

// Where a new session's folder is made: the record folder when one is set,
// else the engine's sessions folder (empty for a --dir run).
inline const std::string& new_session_root(const std::string& record_folder,
                                           const std::string& sessions_root) {
    return record_folder.empty() ? sessions_root : record_folder;
}

// The start-up session's root. The record folder when it is set and passes
// check_record_folder(); otherwise `sessions_root`, and when a set folder
// failed, `notice` says so and where this session goes instead: the engine
// still starts, because an unplugged drive must not keep it from recording.
std::string start_session_root(const std::string& record_folder,
                               const std::string& sessions_root, std::string& notice);

}  // namespace sonora
