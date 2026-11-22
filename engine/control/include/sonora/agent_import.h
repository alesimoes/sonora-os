// SPDX-License-Identifier: GPL-3.0-or-later
//
// session.import_audio for the mix agent (slice T3f). The interface's import
// is a browser and a worker; the agent has neither, so the engine converts
// the file into the session's "Audio Files/" and builds the one Compound
// (AddSource, AddTrack, PlaceRegion at frame 0) the interface would send.
// The agent never forges AddSource itself (kAgentNeverOps): the engine makes
// it from a file it wrote.
//
// Never overwrites: the copy takes a free name. Never unlinks: a failed
// conversion removes only its own unfinished file (import_audio's rule), a
// refused apply leaves the converted copy in the pool folder, unused.
// Control thread only: it reads and writes files and allocates; it runs for
// as long as the conversion takes.
#pragma once

#include <string>

#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora {

struct AgentImport {
    model::Compound edit;
    std::string written;   // the absolute path of the converted copy
};

// `src` absolute; `session_folder` the open session's (empty: refused, an
// unsaved session has no pool). Refused, `why` starting with a kAgent*
// word, while a take is in flight (the copy lands where takes write), for
// a file that does not probe, or one of more than two channels.
bool agent_import_audio(const std::string& session_folder, const std::string& src,
                        const model::Snapshot& doc, bool takes_in_flight, AgentImport& out,
                        std::string& why);

}  // namespace sonora
