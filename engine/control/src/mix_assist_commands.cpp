// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's three commands on the control thread (ADR-0307),
// apart from engine_control_server.cpp, which is long enough. Their Ok
// reply carries the plan or the features in its message, which the
// registry's dispatch clears, so handle() gives them here first. An apply
// becomes the ModelRequest Apply an interface would send, so it meets every
// check an edit meets and the replicas follow it the same way.
#include <memory>
#include <string>

#include "sonora/api/mix_assist.h"
#include "sonora/api/refx_style.h"
#include "sonora/api/wire.h"
#include "sonora/engine_control_server.h"
#include "sonora/mix_analysis_runner.h"
#include "sonora/mix_assist_service.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/replication.h"
#include "sonora/session.h"

namespace sonora {

void EngineControlServer::install_mix_assist_commands() {
    mix_analysis_ = std::make_unique<ThreadedMixAnalysis>();
    mix_assist_ = std::make_unique<MixAssistService>(*mix_analysis_);
    // In the registry only so Hello lists them; take_mix_assist() answers.
    for (const char* id : {api::kCommandProposeMixPlan, api::kCommandMixFeatures,
                           api::kCommandApplyMixPlan, api::kCommandRegisterRefStyle}) {
        registry_.install(id, ExplainingHandler([](const CommandContext&, std::string& why) {
                              why = "the Mix Assistant answers before the registry";
                              return false;
                          }));
    }
}

bool EngineControlServer::take_mix_assist(ClientId from, const api::CommandRequest& r) {
    if (!mix_assist_) return false;
    const model::Snapshot& doc = document_->current();
    const std::shared_ptr<const std::string> folder = session_.folder();
    const std::string dir = folder != nullptr ? *folder : std::string();
    std::string message, why;
    if (r.command == api::kCommandProposeMixPlan || r.command == api::kCommandMixFeatures) {
        const bool ok = r.command == api::kCommandProposeMixPlan
                            ? mix_assist_->propose(doc, dir, r.argument, message, why)
                            : mix_assist_->features(doc, dir, session_.tracks().size(),
                                                    message, why);
        reply(from, r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? message : why);
        return true;
    }
    if (r.command == api::kCommandRegisterRefStyle) {
        const bool ok = register_ref_style(mix_assist_->ref_styles(), r.argument, message, why);
        reply(from, r.seq, ok ? DispatchResult::Ok : DispatchResult::Failed, ok ? message : why);
        return true;
    }
    if (r.command != api::kCommandApplyMixPlan) return false;
    model::Compound compound;
    std::string bytes;
    if (!mix_assist_->prepare_apply(doc, r.argument, compound, why) ||
        !model::encode_operation(model::Operation{compound}, bytes, why)) {
        reply(from, r.seq, DispatchResult::Failed, why);
        return true;
    }
    const model::Snapshot before = doc;
    const std::size_t depth = document_->history().undo_depth();
    api::ModelRequest m;
    m.seq = r.seq;
    m.action = api::ModelAction::Apply;
    m.op = std::move(bytes);
    std::string request;
    api::wire::encode(m, request);
    // Replies on r.seq with the edit's own Ok or refusal.
    handle(from, request);
    const model::Snapshot& after = document_->current();
    if (after.revision != before.revision) {
        mix_assist_->applied(before, compound, after.revision,
                             document_->history().undo_depth() > depth, &after);
    }
    return true;
}

bool EngineControlServer::undo_mix_assist(model::ReplicationUpdate& u, bool& ok,
                                          std::string& why) {
    if (!mix_assist_) return false;
    const MixAssistReceipt* found = mix_assist_->receipt_for(document_->current().revision);
    if (found == nullptr) return false;
    MixAssistReceipt receipt = *found;
    mix_assist_->forget();
    // Nothing of ours to undo: History's next step is someone else's.
    if (!receipt.pushed_step && receipt.restore.ops.empty()) return false;
    if (receipt.restore.ops.empty()) {
        ok = document_->undo(u, why);
    } else {
        if (receipt.pushed_step) {
            // Two updates, in revision order: the step goes, then its values.
            model::ReplicationUpdate step;
            if (!document_->undo(step, why)) {
                ok = false;
                return true;
            }
            send_update(step);
        }
        ok = document_->apply(model::Operation{receipt.restore}, u, why);
    }
    if (ok && receipt.pushed_step) {
        mix_assist_->undone(std::move(receipt), document_->current().revision);
    }
    return true;
}

bool EngineControlServer::redo_mix_assist(model::ReplicationUpdate& u, bool& ok,
                                          std::string& why) {
    if (!mix_assist_) return false;
    const MixAssistReceipt* found = mix_assist_->redo_for(document_->current().revision);
    if (found == nullptr) return false;
    MixAssistReceipt receipt = *found;
    mix_assist_->forget();
    if (receipt.reapply.ops.empty()) {
        ok = document_->redo(u, why);
    } else {
        // As undo: the step comes back, then its values.
        model::ReplicationUpdate step;
        if (!document_->redo(step, why)) {
            ok = false;
            return true;
        }
        send_update(step);
        ok = document_->apply(model::Operation{receipt.reapply}, u, why);
    }
    if (ok) mix_assist_->redone(std::move(receipt), document_->current().revision);
    return true;
}

}  // namespace sonora
