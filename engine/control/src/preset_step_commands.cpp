// SPDX-License-Identifier: GPL-3.0-or-later
//
// Undo and Redo over History, with the values of a plug-in preset load
// (ADR-0393). Control thread only: the values reach the running chain as any
// document value does, through PluginHosting::show().
#include "sonora/engine_control_server.h"

namespace sonora {

bool EngineControlServer::step_history(bool undo, model::ReplicationUpdate& u, std::string& why) {
    // Asked before the step moves: it reads the step History is about to cross.
    const std::optional<model::Operation> values = preset_steps_.values(document_->history(), undo);
    if (!values) return undo ? document_->undo(u, why) : document_->redo(u, why);
    // Two updates, in revision order: the step moves, then its values.
    model::ReplicationUpdate step;
    if (!(undo ? document_->undo(step, why) : document_->redo(step, why))) return false;
    send_update(step);
    return document_->apply(*values, u, why);
}

}  // namespace sonora
