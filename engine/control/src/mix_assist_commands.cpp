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

namespace {
const char* const kMixAssistRecording = "the Mix Assistant applies while stopped; stop the take first";
}  // namespace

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
    // A plan adds buses, sends and inserts: the graph would change under the
    // take (ADR-0379 §2), as Tone Match Apply refuses.
    if (takes_in_flight()) {
        reply(from, r.seq, DispatchResult::Failed, kMixAssistRecording);
        return true;
    }
    model::Compound compound;
    std::string bytes;
    if (!mix_assist_->prepare_apply(doc, dir, r.argument, compound, why) ||
        !model::encode_operation(model::Operation{compound}, bytes, why)) {
        reply(from, r.seq, DispatchResult::Failed, why);
        return true;
    }
    const model::Snapshot before = doc;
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
        // From the operation, not from undo_depth(): a push that evicts the
        // oldest step to fit the budget leaves the depth where it was.
        mix_assist_->applied(before, compound, after.revision,
                             model::is_undoable(model::Operation{compound}), &after);
    }
    return true;
}

// Ours only when the receipt still holds and History's step to move over is
// the one the apply pushed; otherwise History moves its step alone.
const MixAssistReceipt* EngineControlServer::mix_assist_step(bool undo) const {
    if (!mix_assist_) return nullptr;
    const MixAssistReceipt* r = mix_assist_->receipt_for(document_->current().revision);
    if (r == nullptr || !r->pushed_step) return nullptr;
    const model::History& h = document_->history();
    const std::size_t at = h.undo_depth();
    if (undo) return h.can_undo() && h.step_revision(at) == r->step ? r : nullptr;
    return h.can_redo() && h.step_revision(at + 1) == r->step ? r : nullptr;
}

bool EngineControlServer::step_mix_assist(bool undo, model::ReplicationUpdate& u, bool& ok,
                                          std::string& why) {
    const MixAssistReceipt* r = mix_assist_step(undo);
    if (r == nullptr) return false;
    const model::Compound values = undo ? r->restore : r->reapply;
    const std::uint64_t from = r->revision;
    if (values.ops.empty()) {
        ok = undo ? document_->undo(u, why) : document_->redo(u, why);
    } else {
        // Two updates, in revision order: the step moves, then its values.
        model::ReplicationUpdate step;
        if (!(undo ? document_->undo(step, why) : document_->redo(step, why))) {
            ok = false;
            return true;
        }
        send_update(step);
        ok = document_->apply(model::Operation{values}, u, why);
    }
    // Our own values are back: the receipt holds at the new revision.
    if (ok) {
        mix_assist_->rebase(from, document_->current().revision);
    } else {
        mix_assist_->forget();
    }
    return true;
}

}  // namespace sonora
