// SPDX-License-Identifier: GPL-3.0-or-later
//
// EngineControlServer's missing media (ADR-0301): the standing MissingMedia
// set each plan build may change, and RelinkSource brought into the session
// folder before the document applies it.
#include <string>

#include "sonora/api/missing_media.h"
#include "sonora/engine_control_server.h"
#include "sonora/missing_source.h"
#include "sonora/model/operations.h"
#include "sonora/model/relink_source.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"

namespace sonora {

void EngineControlServer::say_missing_media() {
    api::MissingMedia now = missing_source::standing_set(playback_->last_report().missing);
    // Once per change, not per edit: the set stands until it changes.
    if (now == missing_said_) return;
    missing_said_ = std::move(now);
    post_event(api::to_event(missing_said_));
}

std::string EngineControlServer::relink_refusal(model::MemberRef member) const {
    // ADR-0018: the folder does not change under a take.
    if (member.holds<model::RelinkSource>() && takes_in_flight()) {
        return api::missing_media_relink_recording();
    }
    return {};
}

bool EngineControlServer::relinks_into_folder(model::Operation& op, std::string& why) {
    const auto bring = [&](model::RelinkSource* r) {
        if (r == nullptr) return true;
        // Refused before the copy, which a take's refusal would only waste.
        if (takes_in_flight()) {
            why = api::missing_media_relink_recording();
            return false;
        }
        const auto folder = session_.folder();
        if (!folder) {
            why = "the session has no folder to relink into";
            return false;
        }
        return missing_source::into_folder(*folder, r->path, why);
    };
    if (auto* c = model::get_if<model::Compound>(&op)) {
        for (model::Member& m : c->ops) {
            if (!bring(m.get_if<model::RelinkSource>())) return false;
        }
        return true;
    }
    return bring(op.get_if<model::RelinkSource>());
}

}  // namespace sonora
