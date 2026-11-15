// SPDX-License-Identifier: GPL-3.0-or-later
//
// LTC sync on the server's control thread (ADR-0124, amendment of
// 2026-11-15; protocol 79): the command sync.ltc.set, the runner's ticks,
// and the standing LtcSync event (api/ltc_sync.h).
//
// The runner chases through a ServerClient, so its locate, play and stop
// reach the transport the way an interface's do. Without a tap (tests, an
// engine started without one) every setting but "off" is refused, and the
// event still stands, saying off.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "sonora/api/ltc_sync.h"
#include "sonora/api/messages.h"
#include "sonora/model/model.h"
#include "sonora/server_client.h"
#include "sonora/sync/ltc_channel_tap.h"
#include "sonora/sync/ltc_sync_runner.h"

namespace sonora {

class CommandRegistry;

// The open session's timecode as the runner wants it: LTC carries 24, 25,
// 29.97 drop and 30; 23.976 and 29.97 non-drop have no LTC form.
sync::LtcSessionTimecode ltc_session_timecode(const model::Timecode& timecode);

class LtcSyncControl {
public:
    // At most this often, the runner ticks (its silence budget counts
    // ticks), and the event follows a moving timecode.
    static constexpr uint64_t kTickMs = 10;
    static constexpr uint64_t kTimeEventMs = 200;

    struct Deps {
        // The server's post_event(): kept, and sent to every client.
        std::function<void(const api::EngineEvent&)> post;
        // The open session's timecode settings.
        std::function<model::Timecode()> timecode;
    };

    // `tap` may be null: then only "off" is accepted.
    LtcSyncControl(EngineControlServer& server, sync::LtcChannelTap* tap,
                   const sync::LtcSyncFormat& format, Deps deps);

    void install(CommandRegistry& registry);
    // Each control turn, with the steady clock in ms.
    void follow(uint64_t now_ms);
    // A session was opened, or the open one's timecode changed: the chase or
    // the generator starts afresh, or stops, held with its reason, when the
    // session's timecode now refuses the settings.
    void session_opened();
    // Whether the control thread should turn at least every kTickMs.
    bool active() const { return runner_ && runner_->active(); }
    // The event as it stands now; the server announces it at its start.
    void announce();

private:
    bool set(const std::string& argument, std::string& why);
    api::LtcSyncReport report() const;

    ServerClient client_;
    sync::LtcChannelTap* tap_;
    std::unique_ptr<sync::LtcSyncRunner> runner_;
    Deps deps_;
    std::string reason_;   // held until the next accepted request
    // The session timecode the running driver was started for: an edit of
    // the session's rate or start restarts it, as a session open does.
    model::Timecode timecode_;
    api::LtcSyncReport said_;
    uint64_t last_tick_ms_ = 0;
    uint64_t last_time_event_ms_ = 0;
};

}  // namespace sonora
