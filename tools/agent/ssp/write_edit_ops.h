// SPDX-License-Identifier: GPL-3.0-or-later
//
// The edit write tools' arguments as model operations (ai.agent_protocol
// 14.1, slice T3b): region.place/move/trim/split/shift/fade/gain and
// crossfade.set/remove. Pure: no engine, no session; the provider
// (write_edit.h) encodes the result for agent.apply.
//
// Ids in the arguments are the session read's: "pl:12" a playlist, "rgn:40"
// a region, "src:7" a source. A tool that introduces a region takes its id
// from `first_id` and the ones after it, so the caller owns the counter.
#pragma once

#include <string>
#include <vector>

#include <sonora/json/json.h>
#include <sonora/model/operations.h>

namespace sonora::agent::ssp {

// Fills `out` with the tool's operations. False with `why` naming the
// argument the model gave wrongly (an id of the wrong kind, a frame that
// does not fit); the schema already checked types and ranges.
using EditBuilder = bool (*)(const json::Value& args, model::Id first_id,
                             std::vector<model::Operation>& out, std::string& why);

// Null when `tool` is not an edit write tool.
EditBuilder find_edit_builder(const std::string& tool);

// The names of every edit write tool, in coverage order.
std::vector<std::string> edit_tool_names();

// "pl:12" with prefix "pl" is 12. False when the text is not that kind of id.
bool parse_edit_id(const std::string& text, const char* prefix, model::Id& out);

}  // namespace sonora::agent::ssp
