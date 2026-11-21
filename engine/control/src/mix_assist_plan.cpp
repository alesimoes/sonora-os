// SPDX-License-Identifier: GPL-3.0-or-later
//
// A native plan as the wire's text steps, and what an apply overwrites
// (mix_assist_service.h).
#include <set>
#include <string>
#include <utility>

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
    for (const model::DiffLine& l : pv.lines) {
        if (out.diff.size() == api::kMaxMixPlanDiffLines) break;
        out.diff.push_back(diff_text(l));
    }
    return true;
}

model::Compound restore_values(const model::Snapshot& before, const model::Compound& apply) {
    model::Compound restore;
    restore.label = kMixAssistLabel;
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
