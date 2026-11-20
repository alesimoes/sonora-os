// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's missing media (ADR-0301, protocol 104): the standing
// MissingMedia set a test scripts, replayed to a client that attaches later,
// and RelinkSource refused while a take records and logged once applied.
#include "sonora/api/fake_engine.h"

#include <string>

#include "sonora/api/missing_media.h"
#include "sonora/model/operations.h"

namespace sonora::api::testing {

void FakeEngine::set_missing(const MissingMedia& missing) {
    missing_ = missing;
    post_event(to_event(missing_));
}

void FakeEngine::replay_missing() {
    if (!missing_.sources.empty()) post_event(to_event(missing_));
}

std::string FakeEngine::relink_refusal(const model::MemberRef& member) const {
    if (member.holds<model::RelinkSource>() && mode_ == TransportState::Recording) {
        return missing_media_relink_recording();
    }
    return {};
}

void FakeEngine::note_relinks(const model::Operation& op) {
    const auto note = [this](const model::RelinkSource* r) {
        if (r != nullptr) relink_log_.emplace_back(r->source, r->path);
    };
    if (const auto* c = model::get_if<model::Compound>(&op)) {
        for (const model::Member& m : c->ops) note(m.get_if<model::RelinkSource>());
        return;
    }
    note(op.get_if<model::RelinkSource>());
}

}  // namespace sonora::api::testing
