// SPDX-License-Identifier: GPL-3.0-or-later
//
// plugin.retry (ADR-0012 §5.3): the Retry button of a track's refused or
// down plug-in chain. It was in the catalog and handled by nothing, so the
// interface greyed the button (owner, 2026-11-19). Control thread only.
#include <string>

#include "sonora/engine_control_server.h"
#include "sonora/plugin_hosting.h"

namespace sonora {

void EngineControlServer::install_retry_command() {
    registry_.install("plugin.retry", ExplainingHandler([this](const CommandContext& ctx, std::string& why) {
                          if (!hosting_) {
                              why = "this engine is not hosting plug-ins";
                              return false;
                          }
                          if (!ctx.has_target()) {
                              why = "plugin.retry needs a track";
                              return false;
                          }
                          if (!hosting_->retry(document_->current(), static_cast<std::size_t>(ctx.target), why))
                              return false;
                          // As for any change of the chains: they follow the
                          // document, then the plan is built from it.
                          hosting_->show(document_->current(), false);
                          show_document(false);
                          show_inserts(false);
                          return true;
                      }));
}

}  // namespace sonora
