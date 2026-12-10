// SPDX-License-Identifier: GPL-3.0-or-later
//
// A native plan as the wire's text steps, and what an apply overwrites
// (mix_assist_service.h).
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "sonora/mix_assist_service.h"
#include "sonora/model/op_codec.h"

namespace sonora {
namespace {

std::string diff_text(const model::DiffLine& l) {
    switch (l.kind) {
        case model::DiffKind::Added: return l.subject + " added";
        case model::DiffKind::Removed: return l.subject + " removed";
        case model::DiffKind::Changed: break;
    }
    return l.subject + " " + l.field + " " + l.before + " -> " + l.after;
}

std::string step_id(api::MixPlanScope scope, std::size_t index) {
    return std::string(api::mix_plan_scope_name(scope)) + "." + std::to_string(index + 1);
}

bool encode_member(const model::Member& m, std::string& out, std::string& error) {
    const model::Operation op = m.visit([](const auto& leaf) { return model::Operation{leaf}; });
    return model::encode_operation(op, out, error);
}

// ADR-0347: a plan note goes under the first step whose title names its
// subject ("Track Bass" -> a step titled "... Bass ..."), else under the
// last step, so none is lost to a subject no step names. Past
// kMaxMixPlanStepNotes on one step the rest are dropped: the wire refuses
// more, and that many already reads as a list of refusals.
void attach_notes(const std::vector<model::PlanNote>& notes, api::MixPlanReply& out) {
    if (out.steps.empty()) return;
    static const std::string kTrack = "Track ";
    for (const model::PlanNote& n : notes) {
        std::string name = n.subject;
        if (name.compare(0, kTrack.size(), kTrack) == 0) name.erase(0, kTrack.size());
        api::MixPlanStep* under = &out.steps.back();
        for (api::MixPlanStep& s : out.steps) {
            if (!name.empty() && s.title.find(name) != std::string::npos) {
                under = &s;
                break;
            }
        }
        if (under->notes.size() == api::kMaxMixPlanStepNotes) continue;
        under->notes.push_back(n.subject.empty() ? n.text : n.subject + ": " + n.text);
    }
}

}  // namespace

bool to_wire_plan(const model::Snapshot& at, const model::Plan& plan, api::MixPlanScope scope,
                  api::MixPlanReply& out, std::string& error) {
    model::PlanPreview pv;
    if (!model::preview(at, plan, model::Selection::all(plan), pv, error)) return false;
    out = api::MixPlanReply{};
    out.base_revision = plan.base_revision;
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        const model::PlanStep& s = plan.steps[i];
        api::MixPlanStep w;
        w.id = step_id(scope, i);
        w.title = s.title;
        w.reason = s.reason;
        // The wire has no dependency field: the operator reads it, and the
        // engine refuses an apply that leaves a needed step out.
        if (!s.needs.empty()) {
            w.reason += " (needs";
            for (const std::size_t n : s.needs) w.reason += " " + step_id(scope, n);
            w.reason += ")";
        }
        std::string bytes;
        if (!encode_member(s.op, bytes, error)) {
            error = "step " + w.id + ": " + error;
            return false;
        }
        w.members.push_back(std::move(bytes));
        out.steps.push_back(std::move(w));
    }
    attach_notes(plan.notes, out);
    for (const model::DiffLine& l : pv.lines) {
        if (out.diff.size() == api::kMaxMixPlanDiffLines) break;
        out.diff.push_back(diff_text(l));
    }
    return true;
}

model::Compound restore_values(const model::Snapshot& before, const model::Compound& apply) {
    model::Compound restore;
    // Not kMixAssistLabel: that label would make the restore a step of its
    // own (ADR-0366).
    restore.label = "Undo " + std::string(kMixAssistLabel);
    // The value before the apply, once per strip, whatever later members did.
    std::set<model::Id> tracks, sends, buses;
    for (const model::Member& m : apply.ops) {
        if (const auto* s = m.get_if<model::SetMix>()) {
            const model::TrackMix* was = before.mix.find(s->mix.track);
            if (was != nullptr && tracks.insert(s->mix.track).second) {
                restore.ops.push_back(model::SetMix{*was});
            }
        } else if (const auto* s = m.get_if<model::SetSendMix>()) {
            const model::SendMix* was = before.mix.find_send(s->mix.send);
            if (was != nullptr && sends.insert(s->mix.send).second) {
                restore.ops.push_back(model::SetSendMix{*was});
            }
        } else if (const auto* s = m.get_if<model::SetBusMix>()) {
            const model::BusMix* was = before.mix.find_bus(s->mix.bus);
            if (was != nullptr && buses.insert(s->mix.bus).second) {
                restore.ops.push_back(model::SetBusMix{*was});
            }
        }
    }
    return restore;
}

}  // namespace sonora
