// SPDX-License-Identifier: GPL-3.0-or-later
#include "server_tools.h"

namespace sonora::agent {

ServerTools::ServerTools(const ssp::SchemaCatalog& catalog, bridge::AgentSession& session,
                         api::AgentMode mode, const std::string& analyzer)
    : session_tools_(catalog, session, mode),
      command_tools_(catalog, session),
      read_source_(session),
      read_tools_(catalog, read_source_),
      transport_tools_(catalog, session),
      staged_ids_(session),
      edit_tools_(catalog, session, staged_ids_),
      auto_tools_(catalog, session),
      write_session_tools_(catalog, session),
      render_tools_(catalog, session),
      latency_tools_(catalog, session),
      track_tools_(catalog, session),
      media_tools_(catalog, session),
      refx_analyzer_(analyzer.empty() ? ssp::default_refx_program() : analyzer,
                     ssp::default_refx_work_dir()),
      space_proposer_(session),
      refx_tools_(catalog, refx_analyzer_, space_proposer_),
      ui_tools_(catalog, session) {}

std::vector<ssp::ToolProvider*> ServerTools::providers() {
    return {&about_,       &session_tools_,       &command_tools_, &read_tools_,
            &transport_tools_, &edit_tools_,      &auto_tools_,    &write_session_tools_, &render_tools_,
            &latency_tools_,
            &track_tools_, &media_tools_,         &refx_tools_,    &ui_tools_};
}

}  // namespace sonora::agent
