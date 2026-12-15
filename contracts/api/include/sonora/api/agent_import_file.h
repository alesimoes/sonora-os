// SPDX-License-Identifier: GPL-3.0-or-later
//
// source.import_file's argument (ADR-0380 §4): the agent.command the tool
// server sends as tool "source.import_file", command "session.import_audio"
// (kAgentCommandTools, kAgentStagedCommands). The engine copies the file
// into the session's "Audio Files/" off the audio thread and stages, in the
// job's one undo step, the AddSource it mints from that copy, a new track
// when none is named, and the PlaceRegion of the whole file at `at`.
//
// Text: "key<tab>value" lines, the agent session's escapes. A plain
// absolute path with no tab is the older session.import argument and reads
// as {path, new track, at 0}. Not on the audio thread.
#pragma once

#include <cstdint>
#include <string>

namespace sonora::api {

// A file larger than this is refused before a byte is copied: 4 GiB, the
// most a RIFF WAV holds, so a copy never needs RF64 and never fills a stick
// by surprise.
inline constexpr uint64_t kAgentImportMaxBytes = uint64_t{4} << 30;

struct AgentImportFile {
    std::string path;     // absolute; WAV, BWF, RF64 or MP3 (ADR-0378)
    uint64_t track = 0;   // model id of the track to place on; 0: a new track
    uint64_t at = 0;      // session frame where the region starts
    std::string name;     // region (and new track) name; empty: the file's stem
    bool operator==(const AgentImportFile& o) const {
        return path == o.path && track == o.track && at == o.at && name == o.name;
    }
};

std::string encode_agent_import_file(const AgentImportFile& v);
// False, `why` starting "agent:", for a relative path, an unknown or
// repeated key, a number that is not one.
bool decode_agent_import_file(const std::string& text, AgentImportFile& out, std::string& why);

}  // namespace sonora::api
