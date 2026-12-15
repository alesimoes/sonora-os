// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0341 §6: the agent never unlinks a file. A file it deletes or would
// overwrite moves to the trash folder of the session it lies in, and no
// file command touches a source a take in progress writes. Control thread
// only: it touches the filesystem.
#pragma once

#include <string>

namespace sonora {

// The trash beside a session's "Audio Files/": "<folder>/Trash".
inline constexpr const char* kAgentTrashDir = "Trash";

// Empty, or why the agent may not touch `path` now: while a take is open,
// asked for or closing, nothing under the active session folder's
// "Audio Files/" (where takes write). Starts with api::kAgentRecording.
std::string agent_take_source_refusal(const std::string& active_folder, const std::string& path,
                                      bool takes_in_flight);

// Moves `path` into "<session_folder>/Trash/", under a free name, by a
// rename only: a rename that cannot be done (another device, no right)
// refuses rather than copy and delete. `path` must lie inside
// `session_folder`. True with `moved_to`; true and empty `moved_to` when
// `path` does not exist. False, `why` starting with a kAgent* word.
bool agent_trash(const std::string& session_folder, const std::string& active_folder,
                 const std::string& path, bool takes_in_flight, std::string& moved_to,
                 std::string& why);

// ADR-0380 §3: whether catalogue command `id` run with `argument` would
// write over a file that exists, for kAgentHeldFileActs' on_overwrite acts.
// A bounce and stems never do: the bounce takes a free name and stems
// refuse a folder that is there. A save-as or a copy names its file. Any
// other id, a relative or unreadable target: true, the cautious answer.
bool agent_file_act_overwrites(const std::string& id, const std::string& argument);

}  // namespace sonora
