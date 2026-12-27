// SPDX-License-Identifier: GPL-3.0-or-later
//
// PlaybackController's mix: the document's faders, pans, sends, monitoring
// and touch holds written to the Track atomics (ADR-0023 §4, ADR-0027).
#include "sonora/playback_controller.h"

#include <algorithm>
#include <cmath>

#include "playback_mix_convert.h"
#include "sonora/model/record_arm.h"
#include "sonora/session.h"

namespace sonora {

using playback_mix::automation_of;
using playback_mix::monitor_of;
using playback_mix::pan_of;
using playback_mix::vca_factor;

void PlaybackController::apply_mix(const model::Snapshot& snapshot) {
    session_.set_bus_gain(gain_of_db(snapshot.mix.bus.gain_db));
    session_.set_strip_automation(session_.master_strip(),
                                  static_cast<uint8_t>(automation_of(snapshot.mix.bus.automation)));
    // The atomics hold another track order: the plan that moves the tracks
    // carries this mix, or the next show() builds one that does.
    if (!atoms_follow(snapshot)) {
        deferred_mix_ = snapshot;
        apply_sends(snapshot, false);
        return;
    }
    const auto& tracks = snapshot.edit->tracks;
    // A take's file never changes input part way (ADR-0023 §4).
    const bool rolling = session_.transport().state() != TransportState::Stopped;
    const bool take = session_.transport().state() == TransportState::Recording ||
                      record_requested() || !session_.folder_change_refusal().empty();
    for (std::size_t i = 0; i < tracks.size() && i < session_.tracks().size(); ++i) {
        const model::TrackMix* m = snapshot.mix.find(tracks[i]->id);
        if (!m) continue;
        Track& t = *session_.tracks()[i];
        t.set_vca_gain(vca_factor(snapshot, tracks[i]->id));
        // A Latch or Write ride keeps playing after its release until the
        // pass ends, over a document that still holds the old static: a mix
        // edit mid-pass moves the static only, and the pass's end (the next
        // apply once stopped) puts it under the audio again.
        if (rolling && (m->automation == model::AutomationMode::Latch ||
                        m->automation == model::AutomationMode::Write ||
                        m->automation == model::AutomationMode::WriteTrim)) {
            t.set_static_gain(gain_of_db(m->gain_db));
            t.set_static_pan(pan_of(m->pan));
        } else {
            t.set_mix_gain(gain_of_db(m->gain_db));
            t.set_mix_pan(pan_of(m->pan));
        }
        t.set_muted(m->mute);
        t.set_soloed(m->solo);
        t.set_solo_safe(m->solo_safe);
        t.set_punch_enabled(m->track_punch);
        t.set_filters(playback_mix::strip_word(*m));
        t.set_automation(automation_of(m->automation));
        if (!(take && t.rec_armed())) {
            t.set_input(tracks[i]->kind == model::TrackKind::Audio
                            ? input_of(*m, static_cast<uint32_t>(i))
                            : static_cast<uint32_t>(i));
        }
    }
    atoms_order_ = model::track_order(*snapshot.edit);
    // The audio thread counts every engine track's solo: one left on a track
    // the document no longer has (an undone AddTrack) would silence the rest
    // while every replica shows no solo. Only the solo: the old plan renders
    // that track until the new one is resident and swapped in, so a fader or
    // mute reset here would be heard (a muted track at 0 dB), and after the
    // swap nothing renders it.
    for (std::size_t i = tracks.size(); i < session_.tracks().size(); ++i) {
        session_.tracks()[i]->set_soloed(false);
    }
    session_.set_live_tracks(
        static_cast<uint32_t>(std::min(tracks.size(), session_.tracks().size())));
    apply_monitoring(snapshot);
    apply_sends(snapshot);
}

void PlaybackController::apply_sends(const model::Snapshot& snapshot, bool tracks_too) {
    // By strip and slot, as the plan names them (ADR-0022 §5): engine track
    // i is display track i, engine bus b display bus b. A slot left by a
    // removed send keeps its values; no plan edge reads it until a send is
    // there again, and that send's values are written here first.
    const auto engine_tracks = static_cast<uint32_t>(session_.tracks().size());
    const auto put = [&](const std::vector<model::Send>& sends, uint32_t strip) {
        for (const model::Send& sd : sends) {
            const model::SendMix* m = snapshot.mix.find_send(sd.id);
            if (!m) continue;
            session_.set_send(strip, sd.slot, gain_of_db(m->level_db), pan_of(m->pan),
                              m->follow_pan, m->mute, m->pre);
        }
    };
    const auto& tracks = snapshot.edit->tracks;
    for (std::size_t i = 0; tracks_too && i < tracks.size() && i < engine_tracks; ++i) {
        put(tracks[i]->sends, static_cast<uint32_t>(i));
    }
    const auto& buses = snapshot.edit->buses;
    for (std::size_t b = 0; b < buses.size() && b < session_.max_buses(); ++b) {
        const model::BusMix* m = snapshot.mix.find_bus(buses[b].id);
        if (m) {
            session_.set_aux(static_cast<uint32_t>(b), gain_of_db(m->gain_db), pan_of(m->pan),
                             m->mute, m->solo);
            session_.set_strip_automation(static_cast<uint32_t>(b),
                                          static_cast<uint8_t>(automation_of(m->automation)));
        }
        put(buses[b].sends, engine_tracks + static_cast<uint32_t>(b));
    }
    for (std::size_t b = buses.size(); b < session_.max_buses(); ++b) {
        session_.set_aux_solo(static_cast<uint32_t>(b), false);
    }
}

void PlaybackController::apply_gain(const model::Snapshot& snapshot, std::size_t track) {
    if (!atoms_follow(snapshot)) return;
    const auto& tracks = snapshot.edit->tracks;
    if (track >= tracks.size() || track >= session_.tracks().size()) return;
    const model::TrackMix* m = snapshot.mix.find(tracks[track]->id);
    if (!m) return;
    session_.tracks()[track]->set_mix_gain(gain_of_db(m->gain_db));
    session_.tracks()[track]->set_mix_pan(pan_of(m->pan));
}

PlaybackController::Ride PlaybackController::ride_send(const model::Snapshot& snapshot,
                                                       model::Id send, float level) {
    // Strips as apply_sends() numbers them.
    const auto engine_tracks = static_cast<uint32_t>(session_.tracks().size());
    const auto slot_of = [send](const std::vector<model::Send>& sends) -> const model::Send* {
        for (const model::Send& sd : sends) {
            if (sd.id == send) return &sd;
        }
        return nullptr;
    };
    const auto& tracks = snapshot.edit->tracks;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const model::Send* sd = slot_of(tracks[i]->sends);
        if (!sd) continue;
        if (i >= engine_tracks) return Ride::Missing;
        if (!atoms_follow(snapshot)) return Ride::Dropped;
        session_.set_send_level(static_cast<uint32_t>(i), sd->slot, level);
        return Ride::Applied;
    }
    const auto& buses = snapshot.edit->buses;
    for (std::size_t b = 0; b < buses.size() && b < session_.max_buses(); ++b) {
        const model::Send* sd = slot_of(buses[b].sends);
        if (!sd) continue;
        session_.set_send_level(engine_tracks + static_cast<uint32_t>(b), sd->slot, level);
        return Ride::Applied;
    }
    return Ride::Missing;
}

PlaybackController::Ride PlaybackController::ride_aux(const model::Snapshot& snapshot,
                                                      model::Id bus, float gain) {
    const auto& buses = snapshot.edit->buses;
    for (std::size_t b = 0; b < buses.size() && b < session_.max_buses(); ++b) {
        if (buses[b].id != bus) continue;
        session_.set_aux_gain(static_cast<uint32_t>(b), gain);
        return Ride::Applied;
    }
    return Ride::Missing;
}

void PlaybackController::touch_strip(const model::Snapshot& snapshot, model::Id bus, bool held) {
    const auto& buses = snapshot.edit->buses;
    for (std::size_t b = 0; b < buses.size() && b < session_.max_buses(); ++b) {
        if (buses[b].id != bus) continue;
        session_.set_strip_touched(static_cast<uint32_t>(b), held);
        // A Touch ride lives in its lane, not in the fader (ADR-0027 §8):
        // at the release while rolling the fader goes back to its stored
        // value and the lane plays on from there.
        const model::BusMix* m = snapshot.mix.find_bus(bus);
        const bool rolling = session_.transport().state() != TransportState::Stopped;
        if (!held && rolling && m != nullptr && m->automation == model::AutomationMode::Touch) {
            ride_aux(snapshot, bus, gain_of_db(m->gain_db));
        }
        return;
    }
}

void PlaybackController::restore_ride(const model::Snapshot& snapshot, model::Id id) {
    if (const model::SendMix* m = snapshot.mix.find_send(id)) {
        ride_send(snapshot, id, gain_of_db(m->level_db));
    } else if (const model::BusMix* m = snapshot.mix.find_bus(id)) {
        ride_aux(snapshot, id, gain_of_db(m->gain_db));
    }
}

void PlaybackController::touch(const model::Snapshot& snapshot, std::size_t row, uint8_t param,
                               bool held) {
    const auto& tracks = snapshot.edit->tracks;
    const auto& engine = session_.tracks();
    if (row >= tracks.size()) return;
    // By id, not by row: while a plan moving tracks is pending the row is
    // the new order's and the atomics are still the old one's. A track the
    // atomics do not hold yet (a duplicate whose plan has not played) has
    // nothing to hold.
    std::size_t e = row;
    if (atoms_order_) {
        const std::vector<model::Id>& order = *atoms_order_;
        e = engine.size();
        for (std::size_t j = 0; j < order.size(); ++j) {
            if (order[j] == tracks[row]->id) e = j;
        }
    }
    if (e >= engine.size()) return;
    Track& t = *engine[e];
    // A Touch pass keeps the ride in its lane, not in the static value
    // (ADR-0027 §8): the static goes back in the atomic at the release,
    // and the audio thread glides to it from what it last played. Stopped,
    // a ride is the static, which the client saves.
    const model::TrackMix* m = snapshot.mix.find(tracks[row]->id);
    // In Trim the fader rides the volume as in Touch, its movement added to
    // the lane (ADR-0373), and both return as in Touch.
    const bool returns = m != nullptr && (m->automation == model::AutomationMode::Touch ||
                                          m->automation == model::AutomationMode::Trim);
    const bool stopped = session_.transport().state() == TransportState::Stopped;
    // A ride is a pass's when its hold began rolling (ADR-0131 §4), however
    // the transport stands at the release.
    const auto bit = static_cast<uint8_t>(1u << param);
    uint8_t& rolled = held_rolling_[tracks[row]->id];
    const bool pass_ride = (rolled & bit) != 0;
    rolled = static_cast<uint8_t>(held && !stopped ? rolled | bit : rolled & ~bit);
    if (held || !returns || (stopped && !pass_ride)) {
        t.set_touched(param, held);
        return;
    }
    if (!pass_ride) {
        // Moved while stopped: that ride is the static the client saves, so
        // the release returns to where the operator left the fader.
        if (param == kAutoPan) {
            t.set_static_pan(t.pan());
        } else {
            t.set_static_gain(t.gain());
        }
        t.set_touched(param, false);
        return;
    }
    // The static before the release, which orders it, and the played value
    // after: a callback between them returns to static_gain(), while one
    // before the release still plays the ride (#282 review).
    const float pan = pan_of(m->pan);
    const float gain = gain_of_db(m->gain_db);
    if (param == kAutoPan) {
        t.set_static_pan(pan);
    } else {
        t.set_static_gain(gain);
    }
    t.set_touched(param, false);
    if (param == kAutoPan) {
        t.set_pan(pan);
    } else {
        t.set_gain(gain);
    }
}

void PlaybackController::apply_monitoring(const model::Snapshot& snapshot) {
    if (!atoms_follow(snapshot)) return;
    const auto& tracks = snapshot.edit->tracks;
    for (std::size_t i = 0; i < tracks.size() && i < session_.tracks().size(); ++i) {
        const model::TrackMix* m = snapshot.mix.find(tracks[i]->id);
        if (!m) continue;
        Track& t = *session_.tracks()[i];
        if (tracks[i]->kind != model::TrackKind::Audio) {
            // Its engine track carries no audio of its own (ADR-0014 M-1):
            // a capture channel monitored or recorded through it would be
            // another source's sound under its name. Arming is fixed for a
            // take, so an arm left from before stays until the take ends,
            // and add_closed_take() leaves its file out.
            t.set_monitor(Track::Monitor::Off);
            if (session_.transport().state() != TransportState::Recording) {
                t.set_rec_armed(false);
            }
            continue;
        }
        // Record Safe (ADR-0245) put on an armed track takes the arm off,
        // as for a MIDI track above: arming is fixed for a take, so not
        // until it ends. An armed track that became stereo likewise: it would
        // record one side (model::records_every_channel).
        if ((m->record_safe || !model::records_every_channel(*tracks[i])) && session_.transport().state() != TransportState::Recording) {
            t.set_rec_armed(false);
        }
        t.set_monitor(!input_monitoring_ && t.rec_armed() ? Track::Monitor::Off
                                                          : monitor_of(m->monitor));
    }
}

void PlaybackController::follow_take_end(const model::Snapshot& snapshot) {
    const bool recording = session_.transport().state() == TransportState::Recording;
    if (was_recording_ && !recording) apply_monitoring(snapshot);
    was_recording_ = recording;
}

}  // namespace sonora
