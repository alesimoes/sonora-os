// SPDX-License-Identifier: GPL-3.0-or-later
//
// The edit write tools (x-ssp-kind "write": region.*, crossfade.*), slice
// T3b of ai.agent_protocol 14. Each call builds its model operations
// (write_edit_ops.h), encodes them as op_codec bytes and stages them with
// agent.apply: all or none, one undo with the rest of the job. The ops are
// outside ADR-0338's Careful list, so the policy gate admits them in the
// Full profile only; nothing here decides that.
//
// A tool that introduces a region needs a fresh id; the session's counter
// comes from an IdSource (the staged copy), and a refusal that names where
// new ids start (an operator edit moved the counter) is answered once with
// the ids rebased there.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <sonora/model/operations.h>

#include "../bridge/agent_session.h"
#include "schema_catalog.h"
#include "write_edit_ops.h"
#include "tool_provider.h"

namespace sonora::agent::ssp {

// Where the next fresh id is, as of the staged copy.
class IdSource {
public:
    virtual ~IdSource() = default;
    // False with `refusal` set when the staged copy cannot be read.
    virtual bool next_id(model::Id& out, ToolResult& refusal) = 0;
};

class EditWriteProvider final : public ToolProvider {
public:
    EditWriteProvider(const SchemaCatalog& catalog, bridge::AgentSession& session, IdSource& ids)
        : catalog_(catalog), session_(session), ids_(ids) {}

    // The edit tools whose schemas the catalogue holds; one whose schema is
    // missing is not offered.
    std::vector<ToolSpec> tools() const override;
    std::vector<ResourceSpec> resources() const override { return {}; }
    ToolResult call(const std::string& tool, const json::Value& args,
                    const CallContext& ctx) override;
    bool read(const std::string&, json::Value&, std::string& error) override {
        error = "unknown resource";
        return false;
    }

private:
    ToolResult stage(const std::string& tool, const json::Value& args, EditBuilder build,
                     model::Id first_id);

    const SchemaCatalog& catalog_;
    bridge::AgentSession& session_;
    IdSource& ids_;
};

// The id a refusal says new ids start at ("new ids start at 41"), 0 when it
// says none. The model's own words, so a test pins them.
model::Id rebase_hint(const std::string& refusal);

}  // namespace sonora::agent::ssp
