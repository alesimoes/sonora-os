// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ssp/1 tool schemas as the server serves them, read from
// docs/protocol/ssp/v1 (installed beside the binary): one
// <id>.schema.json per tool, and coverage.json, which names the catalogue
// command an agent.command tool runs (ADR-0341). Resource schemas
// (x-ssp-kind "resource") describe reads, not tools, and are skipped.
//
// The ssp extension keys (annotations, x-ssp-*) move into the ToolSpec and
// out of the input schema the model sees, so the validator and the client
// get plain JSON Schema.
#pragma once

#include <string>
#include <vector>

#include <sonora/json/json.h>

#include "tool_provider.h"

namespace sonora::agent::ssp {

class SchemaCatalog {
public:
    // False with `error` naming the file when the directory cannot be read,
    // a schema does not parse or lacks its kind, or coverage.json is
    // malformed. A server that cannot load its schemas does not start.
    bool load(const std::string& dir, std::string& error);

    // Built from parsed documents; load() uses it, and tests too.
    bool add_schema(const json::Value& doc, std::string& error);
    bool apply_coverage(const json::Value& coverage, std::string& error);

    const std::vector<ToolSpec>& specs() const { return specs_; }
    // Null when no schema has that ssp id.
    const ToolSpec* find(const std::string& id) const;
    // Every spec of one x-ssp-kind, sorted by id.
    std::vector<ToolSpec> of_kind(const std::string& kind) const;
    // Every spec agent.command runs (a non-empty `command`), sorted by id.
    std::vector<ToolSpec> commands() const;

private:
    std::vector<ToolSpec> specs_;
};

// `schema` without the ssp extension keys, at every depth.
json::Value plain_schema(const json::Value& schema);

}  // namespace sonora::agent::ssp
