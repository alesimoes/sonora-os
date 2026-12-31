// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer: the Reference view's spectra to the clients (ADR-0419).
#include <string>

#include "engine_control_server_internal.h"
#include "sonora/balance_commands.h"
#include "sonora/engine_control_server.h"
#include "sonora/model/replication.h"

namespace sonora {

void EngineControlServer::follow_balance() {
    // Every turn, not with show_document(): a solo is a mix edit, which
    // builds no plan and never goes through it.
    balance_->follow(document_->current());
    // Its view went with the last client; nobody is left to turn it off.
    if (clients_.empty()) {
        balance_->disable();
        return;
    }
    api::BalanceSpectra spectra;
    if (!balance_->due(steady_ns(), spectra)) return;
    std::string bytes, why;
    if (api::wire::encode(spectra, bytes, why)) send(bytes);
}

}  // namespace sonora
