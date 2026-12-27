// SPDX-License-Identifier: GPL-3.0-or-later
//
// The read tools' answers, as pure functions of the staged session document
// (the JSON the engine's agent.read returns, brain/specs/session-format.md)
// and the tool's arguments. No engine, no I/O: the provider fetches the
// document, these shape and bound it. What the document does not hold (live
// transport position, meters, the plug-in catalogue, record arm, missing
// media, the job's audit trail) has no view here: those are engine gaps
// listed in docs/protocol/ssp/v1/READS.md.
#pragma once

#include <sonora/json/json.h>

#include "tool_provider.h"

namespace sonora::agent::ssp::read {

// session.info / ssp://session: name, rate, counts.
ToolResult session_info(const json::Value& doc);
// session.read: info plus one line per strip (mix state), paged.
ToolResult session_overview(const json::Value& doc, const json::Value& args);
// tracks.list: structure of each track, paged.
ToolResult tracks_list(const json::Value& doc, const json::Value& args);
// track.get: one track and its playlists, with counts of inserts and sends.
ToolResult track_get(const json::Value& doc, const json::Value& args);
// regions.list: the regions of one playlist, paged.
ToolResult regions_list(const json::Value& doc, const json::Value& args);
// sources.list: the audio files the regions play, paged.
ToolResult sources_list(const json::Value& doc, const json::Value& args);
// groups.list: groups, VCAs and folders, paged.
ToolResult groups_list(const json::Value& doc, const json::Value& args);

// mixer.read: faders, pans, sends, outputs and inserts per strip, paged.
ToolResult mixer_read(const json::Value& doc, const json::Value& args);
// insert.get: one insert with every parameter value.
ToolResult insert_get(const json::Value& doc, const json::Value& args);
// automation.read: one strip's lanes, paged, each with its first points.
ToolResult automation_read(const json::Value& doc, const json::Value& args);

// transport.read: the saved transport settings, rate and timecode.
ToolResult transport_read(const json::Value& doc);
// timeline.read: tempo map and markers, each paged.
ToolResult timeline_read(const json::Value& doc, const json::Value& args);

}  // namespace sonora::agent::ssp::read
