// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/session_commands.h"

#include <cstddef>
#include <exception>
#include <memory>
#include <string>

#include "sonora/playback_controller.h"
#include "sonora/playback_only_commands.h"
#include "sonora/session.h"

namespace sonora {

void install_session_commands(CommandRegistry& reg, Session& session, int& take,
                              bool& quit, MayRecord may_record,
                              PlaybackController* playback, PunchFor punch_for,
                              MayArm may_arm, LoopFor loop_for, bool* record_ready,
                              ArmPeers arm_peers, QuickPunchOn quick_punch) {
    // Shared by the handlers that set and clear it; the caller's when given,
    // which it must keep alive as long as `reg`.
    const std::shared_ptr<bool> ready =
        record_ready != nullptr ? std::shared_ptr<bool>(record_ready, [](bool*) {})
                                : std::make_shared<bool>(false);
    const auto loop_take = [loop_for](LoopRange& loop, std::string& refusal) {
        refusal.clear();
        return loop_for && loop_for(loop, refusal);
    };
    // The counter is a hint, never trusted on its own: the folder may hold
    // takes from before a restart, and start_recording() refuses a name that
    // is taken, so the number is re-read from disk before every take.
    const auto open_take = [&session, &take, may_record, punch_for,
                            loop_take](std::string& why) {
        if (may_record && !may_record(why)) return false;
        const int free = session.next_free_take();
        if (take < free) take = free;
        // Asked again here: the ranges are the ones set when the take
        // starts, which behind the gate is later than the press.
        LoopRange loop;
        std::string refusal;
        if (loop_take(loop, refusal)) return session.start_loop(take, loop, &why);
        if (!refusal.empty()) {
            why = refusal;
            return false;
        }
        PunchRange range;
        if (punch_for && punch_for(range)) return session.start_punch(take, range, &why);
        return session.start_recording(take, &why);
    };
    // With a playback controller a take starts behind its residency gate,
    // like a roll: what plays under it must be in memory, and a locate asked
    // just before must have landed, or the take starts somewhere else
    // (ADR-0009 §4.4). The request is answered from pump(); a refusal then
    // comes back through take_record_error().
    const auto start = [&session, open_take, playback, loop_take, punch_for,
                        ready](std::string& why) {
        // Asked for now: no longer ready, whether the take starts or not.
        *ready = false;
        LoopRange loop;
        std::string refusal;
        const bool looped = loop_take(loop, refusal);
        // ADR-0016 C3: refused at the press, before anything waits.
        if (!refusal.empty()) {
            why = refusal;
            return false;
        }
        if (!playback) return open_take(why);
        // Asked once already: a second press is the same request.
        if (!playback->record_requested()) {
            // A loop take records from its pre-roll (ADR-0016 §1), and so
            // does a punch started stopped, as Pro Tools' record with a
            // selection does: the gate then waits for that window too, and
            // the take starts there. Rolling, a punch waits for A where it
            // is (on the fly).
            PunchRange range;
            if (looped) {
                if (!playback->locate(loop.start, why)) return false;
            } else if (session.transport().state() == TransportState::Stopped && punch_for &&
                       punch_for(range)) {
                if (!playback->locate(range.start, why)) return false;
            }
            playback->record(open_take);
        }
        return true;
    };

    // The transport stops whatever the take's fate. Failed reports the take,
    // not the stop: a file that hit the 4 GB limit or a full disk must reach
    // the operator, and this is the moment the session learns of it.
    const auto finish = [&session, &take](std::string& why) {
        const bool ok = session.stop(&why);
        session.disk().start();  // ready for the next take
        ++take;
        return ok;
    };

    reg.install("transport.toggle_record",
                [&session, start, finish, playback](const CommandContext&, std::string& why) {
        if (session.transport().state() == TransportState::Recording) {
            return finish(why);
        }
        // Still waiting for its window: the second press takes it back.
        if (playback && playback->record_requested()) {
            playback->cancel_record();
            return true;
        }
        return start(why);
    });

    // Start, never stop: Pro Tools' Command+Space and F12, Logic's R. Pressed
    // during a take it leaves the take alone rather than closing it and
    // opening the next, which is what a second press of a record key means
    // in both applications.
    // QuickPunch (ADR-0043) is Pro Tools' record key doing what transport.punch
    // does: out at the second press, in again at the third.
    reg.install("transport.record",
                [&session, &take, start, quick_punch](const CommandContext&, std::string& why) {
        if (session.transport().state() == TransportState::Recording) {
            if (quick_punch && quick_punch() && !session.loop_take_running()) {
                session.punch_out();
                ++take;
            }
            return true;
        }
        return start(why);
    });

    // Logic's Record/Record Toggle. During a take it punches out with the
    // transport still rolling, the take closed in band (ADR-0009).
    // Otherwise it starts a take as transport.record does: on the fly at
    // the playhead with no punch range, and with one, only inside [A, B),
    // which is what the lit PUNCH indicator promises (Logic's Autopunch).
    // Stopped, it starts from A less the pre-roll (start). Rolling, before A
    // it waits for A, inside the range it punches in at the playhead, and
    // at or past B start_punch() refuses it. Out at B either way, and the
    // transport stops at B plus the post-roll.
    reg.install("transport.punch", [&session, &take, start, finish,
                                    playback](const CommandContext&, std::string& why) {
        if (session.transport().state() == TransportState::Recording) {
            // Rolling on out of a loop take would leave the loop with the
            // playhead past B; stop ends a loop take (ADR-0016 §1).
            if (session.loop_take_running()) return finish(why);
            session.punch_out();
            ++take;
            return true;
        }
        if (playback && playback->record_requested()) {
            playback->cancel_record();
            return true;
        }
        return start(why);
    });

    // ADR-0020: engine state, heard at the next block; the count-off's
    // bars are the document's (PlaybackController::show()).
    reg.install("transport.toggle_click", [&session](const CommandContext&, std::string&) {
        session.click().set_on(!session.click().on());
        return true;
    });
    reg.install("transport.toggle_count_off", [&session](const CommandContext&, std::string&) {
        session.click().set_count_off(!session.click().count_off());
        return true;
    });

    // A roll is not a take: stopping it closes no file and uses no take
    // number.
    reg.install("transport.stop",
                [&session, finish, playback, ready](const CommandContext&, std::string& why) {
        *ready = false;
        const TransportState state = session.transport().state();
        if (state == TransportState::Recording) return finish(why);
        if (playback) {
            playback->stop();
        } else {
            session.stop_playback();
        }
        return true;
    });

    if (playback) {
        // With a range (the interface's selection), Pro Tools' play of a
        // selection: from its start less the pre-roll to its end plus the
        // post-roll. Without one, from the playhead with no end.
        const auto roll = [playback](const CommandContext& ctx, std::string& why) {
            if (ctx.argument.empty()) {
                playback->play();
                return true;
            }
            uint64_t from = 0;
            uint64_t to = 0;
            return parse_play_range(ctx.argument, from, to, why) &&
                   playback->play_range(from, to, why);
        };
        // Rolls once the window at the playhead is resident (ADR-0009 §4.4).
        // Record-ready, it is the take instead, with the document's punch
        // range and not the argument's play range.
        reg.install("transport.play", [&session, roll, start, playback, ready](
                                          const CommandContext& ctx, std::string& why) {
            if (session.transport().state() != TransportState::Stopped) return true;
            if (*ready && !playback->record_requested()) return start(why);
            return roll(ctx, why);
        });
        // Space in Pro Tools: plays, or stops whatever is running, a take
        // included.
        reg.install("transport.toggle_play", [&session, finish, playback, roll, start, ready](
                                                 const CommandContext& ctx, std::string& why) {
            const TransportState state = session.transport().state();
            if (state == TransportState::Recording) return finish(why);
            if (state == TransportState::Rolling || playback->play_requested() ||
                playback->record_requested()) {
                playback->stop();
                return true;
            }
            if (*ready) return start(why);
            return roll(ctx, why);
        });
        // The phone's play and stop (ADR-0361 section 3); `ready` lives as
        // long as the handlers above that capture it.
        install_playback_only_commands(reg, session, *playback, ready.get());
        // Pro Tools' Record (ADR-0009 update of 2026-11-01, record-ready):
        // the blinking button, a take that starts on Play. Logic's R stays
        // transport.record, which starts the take at once.
        reg.install("transport.record_ready", [&session, playback, ready](const CommandContext&,
                                                                          std::string& why) {
            const TransportState state = session.transport().state();
            // As a second transport.record press: the take is left alone.
            if (state == TransportState::Recording) return true;
            if (playback->record_requested()) {
                playback->cancel_record();
                return true;
            }
            // Ready while rolling would have Play do nothing, and starting
            // the take here is what this key must not do.
            if (state != TransportState::Stopped || playback->play_requested()) {
                why = "the transport is playing: stop first, then press Record";
                return false;
            }
            if (*ready) {
                *ready = false;
                return true;
            }
            bool armed = false;
            for (const auto& tr : session.tracks()) armed = armed || tr->rec_armed();
            if (!armed) {
                why = "no track is armed: arm a track, then press Record";
                return false;
            }
            *ready = true;
            return true;
        });
        // Record-ready survives a locate, as in Pro Tools: Record, click
        // where the take should start, Play (owner, 2026-12-03; ADR-0009
        // update of that date). Ready only exists while stopped, so the
        // locate never moves a roll that is about to become a take.
        reg.install("transport.return_to_zero",
                    [playback](const CommandContext&, std::string& why) { return playback->locate(0, why); });
        // Marker recall. Rolling, the roll goes on from the frame once its
        // window is resident, as return to zero's does.
        reg.install("transport.locate",
                    [playback](const CommandContext& ctx, std::string& why) {
            uint64_t frame = 0;
            if (!parse_locate_frame(ctx.argument, frame, why)) return false;
            return playback->locate(frame, why);
        });
    }

    // Arming is fixed for the length of a take. process() writes a track
    // only while it is armed but leaves its file open, so a track disarmed
    // and re-armed mid-take resumes with no gap and drifts out of sync with
    // the others; a track armed mid-take has no file, and its ring fills and
    // counts overruns. Refusing here keeps the audio thread as it is.
    const auto take_running = [&session](std::string& why) {
        if (session.transport().state() != TransportState::Recording) {
            return false;
        }
        why = "arming cannot change during a take; stop first";
        return true;
    };

    reg.install("track.toggle_arm",
                [&session, take_running, may_arm, arm_peers](const CommandContext& ctx,
                                                             std::string& why) {
        // No selection exists yet, and guessing a track is the
        // port-ordering defect in another form.
        if (!ctx.has_target()) {
            why = "no track given, and there is no selection yet";
            return false;
        }
        const std::size_t idx = static_cast<std::size_t>(ctx.target);
        if (idx >= session.tracks().size()) {
            why = "there is no track " + std::to_string(idx + 1);
            return false;
        }
        if (take_running(why)) return false;
        auto& tr = session.tracks()[idx];
        if (!tr->rec_armed() && may_arm && !may_arm(idx, why)) return false;
        const bool arm = !tr->rec_armed();
        tr->set_rec_armed(arm);
        // The group follows the track that was pressed. A peer that may not
        // record (a MIDI track) is left as it is rather than refusing the
        // press, and a peer is armed only if the take is not running, which
        // was checked above. "alone" is the operator's group override
        // modifier (ui.group_override_modifier): this track, not its group.
        if (arm_peers && ctx.argument != "alone") {
            for (const std::size_t peer : arm_peers(idx)) {
                if (peer >= session.tracks().size() || peer == idx) continue;
                std::string ignored;
                if (arm && may_arm && !may_arm(peer, ignored)) continue;
                session.tracks()[peer]->set_rec_armed(arm);
            }
        }
        return true;
    });

    // Staggered inside the session for "all" (Session::reset_meters()); a
    // single meter is one reset in one callback.
    reg.install("meters.reset", [&session](const CommandContext& ctx, std::string& why) {
        const std::string& a = ctx.argument;
        if (a.empty() || a == "all") {
            session.reset_meters();
            return true;
        }
        if (a == "master") {
            session.reset_meter(-1);
            return true;
        }
        std::size_t used = 0;
        unsigned long idx = 0;
        try {
            idx = std::stoul(a, &used);
        } catch (const std::exception&) {
            used = 0;
        }
        if (used == 0 || used != a.size()) {
            why = "meters.reset takes all, master or a track index, not \"" + a + "\"";
            return false;
        }
        if (idx >= session.tracks().size()) {
            why = "there is no track " + std::to_string(idx + 1);
            return false;
        }
        session.reset_meter(static_cast<int>(idx));
        return true;
    });

    reg.install("track.arm_all",
                [&session, take_running, may_arm](const CommandContext&, std::string& why) {
        if (take_running(why)) return false;
        // Every track that may record; the others stay as they are.
        std::size_t skipped = 0;
        std::string first_refusal;
        for (std::size_t i = 0; i < session.tracks().size(); ++i) {
            std::string refused;
            if (may_arm && !may_arm(i, refused)) {
                if (skipped++ == 0) first_refusal = refused;
                continue;
            }
            session.tracks()[i]->set_rec_armed(true);
        }
        // An Ok that armed nothing (a session of MIDI tracks) reads as a key
        // that did nothing.
        if (skipped != 0 && skipped == session.tracks().size()) {
            why = "no track can be armed: " + first_refusal;
            return false;
        }
        return true;
    });

    reg.install("track.disarm_all",
                [&session, take_running](const CommandContext&, std::string& why) {
        if (take_running(why)) return false;
        for (const auto& tr : session.tracks()) tr->set_rec_armed(false);
        return true;
    });

    reg.install("app.quit", [&](const CommandContext&) {
        quit = true;
        return true;
    });
}

}  // namespace sonora
