// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/playback_only_commands.h"

#include <string>

#include "sonora/command.h"
#include "sonora/playback_controller.h"
#include "sonora/session.h"

namespace sonora {

namespace {

constexpr const char* kTakeRefusal =
    "a take is running or about to start; the phone cannot play or stop it";

}  // namespace

bool take_in_progress(Session& session, const PlaybackController& playback, bool record_ready) {
    // Recording covers a punch still in its pre-roll and a loop take: both
    // put the transport there when they start, before capture_from.
    return session.transport().state() == TransportState::Recording ||
           session.recording_take() != 0 || playback.record_requested() || record_ready;
}

void install_playback_only_commands(CommandRegistry& reg, Session& session,
                                    PlaybackController& playback, const bool* record_ready) {
    const auto busy = [&session, &playback, record_ready]() {
        return take_in_progress(session, playback, record_ready != nullptr && *record_ready);
    };

    // transport.play is the take while record-ready; this one never is.
    reg.install("transport.playback_start",
                [&session, &playback, busy](const CommandContext&, std::string& why) {
        if (busy()) {
            why = kTakeRefusal;
            return false;
        }
        if (session.transport().state() != TransportState::Stopped) return true;
        playback.play();
        return true;
    });

    // transport.stop closes a take and clears record-ready; this one does
    // neither. Record-ready with nothing rolling is answered Ok untouched,
    // so a phone's stop never disarms the operator's Record.
    reg.install("transport.playback_stop",
                [&session, &playback, record_ready](const CommandContext&, std::string& why) {
        const bool ready = record_ready != nullptr && *record_ready;
        if (take_in_progress(session, playback, false)) {
            why = kTakeRefusal;
            return false;
        }
        if (ready) return true;
        playback.stop();
        return true;
    });
}

}  // namespace sonora
