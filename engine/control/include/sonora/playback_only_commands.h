// SPDX-License-Identifier: GPL-3.0-or-later
//
// transport.playback_start and transport.playback_stop (ADR-0361 section 3),
// the only transport commands the phone helper sends.
#pragma once

namespace sonora {

class CommandRegistry;
class PlaybackController;
class Session;

// Whether a take is running (a punch in its pre-roll and a loop take
// included), waits for its window, or would begin on the next Play
// (record-ready). Control thread.
bool take_in_progress(Session& session, const PlaybackController& playback,
                      bool record_ready);

// Neither command ever starts, ends or disarms a take: both are refused
// while take_in_progress() holds, and record-ready is left as it is.
// `session`, `playback` and `record_ready` (the caller's, only read) must
// outlive `reg`.
void install_playback_only_commands(CommandRegistry& reg, Session& session,
                                    PlaybackController& playback, const bool* record_ready);

}  // namespace sonora
