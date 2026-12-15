// SPDX-License-Identifier: GPL-3.0-or-later
//
// The explicit targets of a staged document command (ADR-0380 E2). The
// engine has no selection, so the agent names what a command acts on in its
// argument as key=value words: "tracks=trk:1,trk:2 from=0 to=48000",
// "regions=rgn:5 db=-3", "name=Lead Vox" (docs/protocol/ssp/mcp-server.md,
// Staged commands). `name` takes the rest of the line, spaces included, so
// it comes last. An id is the opaque form the reads issue ("trk:12") or the
// bare number. Control thread only: it allocates.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora {

class AgentCmdArgs {
public:
    // False, `why` starting with kAgentPolicy: a word without '=', a key
    // given twice, a key this grammar does not know.
    bool parse(const std::string& text, std::string& why);

    bool has(const char* key) const { return fields_.count(key) != 0; }
    std::string text(const char* key) const;
    // Each id of a comma-separated list, with or without `prefix` ("trk:").
    bool ids(const char* key, const char* prefix, std::vector<model::Id>& out,
             std::string& why) const;
    bool id(const char* key, const char* prefix, model::Id& out, std::string& why) const;
    // A frame: a whole number from 0.
    bool frames(const char* key, model::Frames& out, std::string& why) const;
    // A finite number.
    bool number(const char* key, double& out, std::string& why) const;

private:
    std::map<std::string, std::string> fields_;
};

}  // namespace sonora
