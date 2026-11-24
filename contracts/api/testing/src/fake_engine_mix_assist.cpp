// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's Mix Assistant (ADR-0307, protocol 106): scripted answers for
// the interface's tests. The engine's planners and its one-undo apply are
// held to engine/control's own tests; the fake checks the arguments with
// the contract's decoders and the revision as the engine does.
#include "sonora/api/fake_engine.h"

#include <string>
#include <utility>

#include "sonora/api/mix_assist.h"
#include "sonora/api/mix_plan_ab.h"
#include "sonora/api/refx_style.h"

namespace sonora::api::testing {

bool FakeEngine::mix_assist_command(const CommandRequest& r, std::string& text) {
    if (r.command == kCommandProposeMixPlan) {
        MixPlanScope scope{};
        std::string style;   // ADR-0336: accepted, the fake plans the same
        if (!decode_mix_plan_request(r.argument, scope, style, text)) return false;
        mix_plan_scopes_.push_back(scope);
        mix_plan_styles_.push_back(style);
        if (!mix_planned_) {
            text = "session is empty";
            return false;
        }
        text = encode_mix_plan_reply(mix_plan_);
        return true;
    }
    if (r.command == kCommandRegisterRefStyle) {
        // The fake keeps what it got; the ranges are engine/control's.
        RefStyleRegistration style;
        if (!decode_ref_style(r.argument, style, text)) return false;
        text = std::string(kRefxStylePrefix) + style.tag;
        ref_styles_.push_back(std::move(style));
        return true;
    }
    if (r.command == kCommandMixFeatures) {
        text = mix_features_;
        return true;
    }
    if (r.command == kCommandMixPlanAb) {
        MixPlanAb ab;
        if (!decode_mix_plan_ab(r.argument, ab, text)) return false;
        if (!mix_planned_ || ab.plan.base_revision != mix_plan_.base_revision) {
            text = kMixPlanStale;
            return false;
        }
        MixPlanAbReply out;
        out.side = ab.side;
        out.matched = true;
        out.trim_cdb = ab.side == MixAbSide::B ? mix_ab_trim_cdb_ : 0;
        mix_plan_abs_.push_back(std::move(ab));
        text = encode_mix_plan_ab_reply(out);
        return true;
    }
    MixPlanApply apply;
    if (!decode_mix_plan_apply(r.argument, apply, text)) return false;
    if (!mix_planned_ || apply.base_revision != mix_plan_.base_revision) {
        text = kMixPlanStale;
        return false;
    }
    mix_plan_applied_.push_back(std::move(apply));
    text.clear();
    return true;
}

}  // namespace sonora::api::testing
