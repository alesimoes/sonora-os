// SPDX-License-Identifier: GPL-3.0-or-later
//
// FakeEngine's engine.rate.switch (ADR-0270, protocol 92): the engine's
// refusals, and in place of its restart the state the engine that comes
// back has: Hello at the new rate and an empty Untitled document at it, sent
// to every client as a Snapshot. The link does not drop, so a test sees the
// interface follow the rate without a reconnect loop.
#include "sonora/api/fake_engine.h"

#include <memory>
#include <string>

#include "sonora/api/engine_rate.h"
#include "sonora/model/model.h"
#include "sonora/model/replication.h"

namespace sonora::api::testing {

bool FakeEngine::rate_switch_command(const CommandRequest& r, std::string& why) {
    uint32_t rate = 0;
    if (!parse_switch_rate(r.argument, rate, why)) return false;
    if (mode_ == TransportState::Recording || record_requested_) {
        why = "a take is recording; stop it before changing the sample rate";
        return false;
    }
    if (rate == cfg_.sample_rate) return true;
    cfg_.sample_rate = rate;
    hello_.sample_rate = rate;
    model::SessionSettings settings;
    settings.name = "Untitled";
    settings.session_id = model::new_session_id();
    settings.sample_rate = rate;
    document_ = std::make_unique<model::Document>(
        model::new_session_with_tracks(settings, hello_.track_names),
        model::History::kDefaultBudget, cfg_.midi_max_entries);
    model::ReplicationUpdate u;
    if (!document_->snapshot(u, why, wire::kMaxModelBytes)) return false;
    broadcast(u);
    ++rate_switches_;
    return true;
}

}  // namespace sonora::api::testing
