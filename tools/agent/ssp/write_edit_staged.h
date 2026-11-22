// SPDX-License-Identifier: GPL-3.0-or-later
//
// The id counter of the engine's staged copy, read through agent.read: the
// session-file bytes decode to a snapshot whose next_id is max(id) + 1. That
// can sit below the engine's own counter (an undone track keeps its ids
// used); EditWriteProvider rebases on the refusal that says so.
#pragma once

#include "../bridge/agent_session.h"
#include "write_edit.h"

namespace sonora::agent::ssp {

class StagedIdSource final : public IdSource {
public:
    explicit StagedIdSource(bridge::AgentSession& session) : session_(session) {}
    bool next_id(model::Id& out, ToolResult& refusal) override;

private:
    bridge::AgentSession& session_;
};

}  // namespace sonora::agent::ssp
