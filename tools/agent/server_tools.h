// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every tool provider the server registers, built in one place so the
// executable and the conformance test serve the same set (ADR-0380 slice
// T1: each coverage.json row with a tool is registered, proved by the test
// on this list, not on a copy of it). Owns the providers; the catalogue and
// the agent session outlive it.
#pragma once

#include <string>
#include <vector>

#include "bridge/agent_session.h"
#include "ssp/about_provider.h"
#include "ssp/latency_provider.h"
#include "ssp/read_provider.h"
#include "ssp/refx_process.h"
#include "ssp/refx_provider.h"
#include "ssp/render_provider.h"
#include "ssp/schema_catalog.h"
#include "ssp/session_provider.h"
#include "ssp/ui_provider.h"
#include "ssp/write_auto.h"
#include "ssp/write_edit.h"
#include "ssp/write_edit_staged.h"
#include "ssp/write_media.h"
#include "ssp/write_session.h"
#include "ssp/write_track_provider.h"
#include "ssp/write_transport.h"

namespace sonora::agent {

class ServerTools {
public:
    // `analyzer`: the reference analyser's program, empty for the default.
    ServerTools(const ssp::SchemaCatalog& catalog, bridge::AgentSession& session,
                api::AgentMode mode, const std::string& analyzer);
    ServerTools(const ServerTools&) = delete;
    ServerTools& operator=(const ServerTools&) = delete;

    std::vector<ssp::ToolProvider*> providers();

private:
    ssp::AboutProvider about_;
    ssp::SessionProvider session_tools_;
    ssp::CommandProvider command_tools_;
    ssp::AgentSessionSource read_source_;
    ssp::ReadProvider read_tools_;
    ssp::TransportProvider transport_tools_;
    ssp::StagedIdSource staged_ids_;
    ssp::EditWriteProvider edit_tools_;
    ssp::WriteAutoProvider auto_tools_;
    ssp::SessionWriteProvider write_session_tools_;
    ssp::RenderProvider render_tools_;
    ssp::LatencyProvider latency_tools_;
    ssp::WriteTrackProvider track_tools_;
    ssp::MediaProvider media_tools_;
    ssp::ProcessRefxAnalyzer refx_analyzer_;
    ssp::SessionSpaceProposer space_proposer_;
    ssp::RefxProvider refx_tools_;
    ssp::UiProvider ui_tools_;
};

}  // namespace sonora::agent
