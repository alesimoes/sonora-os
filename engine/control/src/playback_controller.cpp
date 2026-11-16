// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/playback_controller.h"

#include <algorithm>
#include <cmath>
#include <thread>

#include "sonora/model/operations.h"
#include "sonora/session.h"

namespace sonora {
namespace {

// The document validates count_off_bars against the model's bound and the
// click clamps to its own; they are the same number or one rejects what the
// other plays.
static_assert(Click::kMaxCountOffBars == model::kMaxCountOffBars,
              "the count-off bar limit differs between the model and the click");

Track::Monitor monitor_of(model::MonitorMode m) {
    switch (m) {
        case model::MonitorMode::Input:
            return Track::Monitor::Input;
        case model::MonitorMode::Off:
            return Track::Monitor::Off;
        case model::MonitorMode::Auto:
            break;
    }
    return Track::Monitor::Auto;
}

// The same seven modes in the same order (ADR-0027 §1, §8).
Track::Automation automation_of(model::AutomationMode m) {
    static_assert(static_cast<int>(model::AutomationMode::WriteTrim) ==
                      static_cast<int>(Track::Automation::WriteTrim),
                  "the model's automation modes and the engine's differ");
    return static_cast<Track::Automation>(static_cast<uint8_t>(m));
}

float pan_of(float pan) {
    if (std::isnan(pan)) return 0.0f;
    return std::clamp(pan, -1.0f, 1.0f);
}

}  // namespace

PlaybackController::PlaybackController(Session& session) : session_(session) {
    const PlaybackConfig& pb = session.config().playback;
    limits_.engine_tracks = static_cast<uint32_t>(session.tracks().size());
    limits_.channels_per_track = session.config().channels_per_track;
    limits_.max_segments = pb.max_segments;
    limits_.max_chunk_slots = pb.max_chunk_slots;
    limits_.chunk_frames = pb.chunk_frames;
    limits_.window_frames = session.window_frames();
    limits_.pool_chunks = session.reader().pool_chunks();
    limits_.max_delay_frames = session.max_delay_frames();
    limits_.delay_lines = session.delay_lines();
    limits_.max_buses = session.max_buses();
    limits_.max_plugin_lanes = pb.max_plugin_lanes;
    playing_continuity_ = PlanContinuity(session.delay_lines());
}

PlaybackController::~PlaybackController() {
    // The plans this side still owns may be in the reader's hands: drop
    // them from its set, and free them only once it says so. Never on a
    // timeout; a reader that does not answer leaks them instead.
    DiskReader& reader = session_.reader();
    PlaybackPlan* const pending = pending_;
    pending_ = nullptr;
    const uint64_t gen = serve();
    if (reader.running()) {
        for (int i = 0; i < 2000 && reader.adopted() < gen; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    } else {
        reader.run_pass();
    }
    if (reader.adopted() < gen) return;
    if (pending) destroy_plan(pending);
    for (const Dropped& d : cancelled_) destroy_plan(d.plan);
}

bool PlaybackController::registered(const model::Source& source, uint32_t& slot,
                                    std::string& error) {
    std::string path = *session_.folder() + "/" + source.path;
    const auto it = slots_.find(path);
    if (it != slots_.end()) {
        slot = it->second;
        return true;
    }
    // The engine's table is append-only, so a slot, once given, is the
    // file's for the run. A file is not rewritten under its name: a take
    // number is never reused in a folder (Session::next_free_take()).
    if (!session_.reader().add_source(path, slot, error)) return false;
    slots_.emplace(std::move(path), slot);
    return true;
}

void PlaybackController::folder_renamed(const std::string& from, const std::string& to) {
    const std::string prefix = from + "/";
    std::unordered_map<std::string, uint32_t> moved;
    moved.reserve(slots_.size());
    for (auto& [path, slot] : slots_) {
        if (path.compare(0, prefix.size(), prefix) == 0) {
            moved.emplace(to + "/" + path.substr(prefix.size()), slot);
        } else {
            moved.emplace(path, slot);
        }
    }
    slots_ = std::move(moved);
}

uint64_t PlaybackController::serve() {
    return session_.reader().serve(session_.plans().current(), pending_,
                                   static_cast<int64_t>(locate_target_), locate_serial_);
}

bool PlaybackController::atoms_follow(const model::Snapshot& snapshot) const {
    return pending_mix_serial_ == 0 && adopting_ == nullptr &&
           (!atoms_order_ || *atoms_order_ == model::track_order(*snapshot.edit));
}

static float vca_factor(const model::Snapshot& snapshot, model::Id track) {
    float db = 0.0f;
    for (const model::Vca& v : snapshot.edit->vcas) {
        if (std::find(v.members.begin(), v.members.end(), track) == v.members.end()) continue;
        const model::VcaMix* m = snapshot.mix.find_vca(v.id);
        if (m == nullptr) continue;
        // A muted VCA mutes what it holds; its dB add otherwise (ADR-0048 §3).
        if (m->mute) return 0.0f;
        db += m->gain_db;
    }
    return gain_of_db(db);
}

void PlaybackController::apply_mix(const model::Snapshot& snapshot) {
    session_.set_bus_gain(gain_of_db(snapshot.mix.bus.gain_db));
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
                        m->automation == model::AutomationMode::Write)) {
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
        t.set_automation(automation_of(m->automation));
        if (!(take && t.rec_armed())) {
            t.set_input(tracks[i]->kind == model::TrackKind::Audio && !m->input.empty()
                            ? m->input.front()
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
    session_.tracks()[track]->set_mix_pan(m->pan);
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
    // The trim fader has no static value to put back. In Trim the pan
    // returns as in Touch (session.cpp), so its static goes back too; the
    // volume is not held there, so there is no volume release to restore.
    const bool returns = m != nullptr && (m->automation == model::AutomationMode::Touch ||
                                          m->automation == model::AutomationMode::Trim);
    const bool stopped = session_.transport().state() == TransportState::Stopped;
    // A ride is a pass's when its hold began rolling (ADR-0131 §4), however
    // the transport stands at the release.
    const auto bit = static_cast<uint8_t>(1u << param);
    uint8_t& rolled = held_rolling_[tracks[row]->id];
    const bool pass_ride = (rolled & bit) != 0;
    rolled = static_cast<uint8_t>(held && !stopped ? rolled | bit : rolled & ~bit);
    if (held || param == kAutoTrim || !returns || (stopped && !pass_ride)) {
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
        // until it ends.
        if (m->record_safe && session_.transport().state() != TransportState::Recording) {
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

bool PlaybackController::show(const model::Snapshot& snapshot, std::string& error) {
    // Before the plan, which can be refused: the next take's files name
    // their track and session by what the document says now either way.
    const auto& tracks = snapshot.edit->tracks;
    for (std::size_t i = 0; i < session_.tracks().size(); ++i) {
        session_.tracks()[i]->set_document_id(i < tracks.size() ? tracks[i]->id : 0);
    }
    session_.set_session_name(snapshot.settings.name);
    session_.set_session_id(snapshot.settings.session_id);
    // The roll loops over the document's loop range while loop playback is
    // on (ADR-0016, engine.transport.loop and update "the loop on switch").
    // One too short for the session to loop plays straight through, as no
    // range does.
    const auto& loop = snapshot.settings.transport.loop;
    if (!snapshot.settings.transport.loop_playback || loop[0] < 0 || loop[1] <= loop[0] ||
        !session_.set_loop(static_cast<uint64_t>(loop[0]), static_cast<uint64_t>(loop[1]))) {
        session_.set_loop(0, 0);
    }
    const model::Transport& tr = snapshot.settings.transport;
    // Pre/Post-Roll off (ADR-0043): kept in the document, not used.
    pre_roll_ = tr.rolls_on ? static_cast<uint64_t>(std::max<model::Frames>(tr.pre_roll, 0)) : 0;
    post_roll_ = tr.rolls_on ? static_cast<uint64_t>(std::max<model::Frames>(tr.post_roll, 0)) : 0;
    session_.set_input_only(tr.input_only);
    session_.click().set_count_off_bars(tr.count_off_bars);
    PlaybackPlan* plan = nullptr;
    PlanReport report;
    const SourceSlot slot = [this](const model::Source& s, uint32_t& out, std::string& e) {
        return registered(s, out, e);
    };
    PlanContinuity continuity = playing_continuity_;
    if (!build_plan(snapshot, limits_, slot, resolver_, lane_resolver_, continuity,
                    session_.plans().next_epoch(), plan, report, error)) {
        return false;
    }
    // The slots are laid out in the builder's chunk size and read in the
    // reader's: two sizes would play the wrong frames. Both come from the
    // same session setting, so this is a wiring error, refused in every
    // build type rather than asserted in one.
    if (plan->chunk_frames != session_.reader().chunk_frames()) {
        destroy_plan(plan);
        error = "plan chunk size " + std::to_string(plan->chunk_frames) +
                " is not the reader's " + std::to_string(session_.reader().chunk_frames());
        return false;
    }
    // ADR-0023 §4: tracks that land on other engine tracks take their mix
    // with them in the plan, and the atomics follow once it is published.
    std::vector<model::Id> order = model::track_order(*snapshot.edit);
    for (uint32_t e = 0; e < plan->track_mix_count; ++e) {
        plan->track_mix[e].track = e < order.size() ? order[e] : 0;
    }
    // While a published plan's mix waits to be adopted, the atomics are
    // about to change order: a plan matching them now may still be held
    // at the gate when they do, and would then play against the adopted
    // order. So it carries its own mix, whatever order it has (#262
    // review N2).
    const bool moves = atoms_order_ && (*atoms_order_ != order || adopting_ != nullptr);
    if (moves) {
        if (++mix_serial_ == 0) ++mix_serial_;   // 0 means "no mix"
        plan->mix_serial = mix_serial_;
        fill_track_mix(*plan, snapshot);
        pending_order_ = std::move(order);
    }
    pending_mix_serial_ = moves ? plan->mix_serial : 0;
    report_ = report;
    last_built_epoch_ = plan->epoch;
    pending_continuity_ = std::move(continuity);
    PlaybackPlan* const cancelled = pending_;
    pending_ = plan;
    pending_gen_ = serve();
    // Never published, so no block can hold it: it goes as soon as the
    // reader has let go, without the epoch wait (ADR-0009 §4.2).
    if (cancelled) cancelled_.push_back({cancelled, pending_gen_});
    // Back to the order the atomics hold (an edit undone before its plan
    // played): what was deferred meanwhile can be written now.
    if (!moves && deferred_mix_) {
        const model::Snapshot deferred = std::move(*deferred_mix_);
        deferred_mix_.reset();
        apply_mix(deferred);
    }
    return true;
}

void PlaybackController::fill_track_mix(PlaybackPlan& plan, const model::Snapshot& snapshot) const {
    const auto& tracks = snapshot.edit->tracks;
    const auto& engine = session_.tracks();
    const std::vector<model::Id>& before = *atoms_order_;
    const model::TrackMix none;
    for (std::size_t e = 0; e < plan.track_mix_count && e < engine.size(); ++e) {
        PlanTrackMix& m = plan.track_mix[e];
        const Track& t = *engine[e];
        // No document track lands here, and nothing renders it once the
        // plan plays; only its solo and arm must go, or they would silence
        // the other tracks or record a track that is not there.
        m.gain = t.gain();
        m.vca = t.vca_gain();
        m.pan = t.pan();
        m.mute = t.muted();
        m.solo = false;
        m.solo_safe = t.solo_safe();
        m.armed = false;
        m.monitor = static_cast<uint8_t>(t.monitor());
        m.automation = static_cast<uint8_t>(t.automation());
        m.input = static_cast<uint32_t>(e);
        if (e >= tracks.size()) continue;
        const model::TrackEdit& doc = *tracks[e];
        const bool audio = doc.kind == model::TrackKind::Audio;
        for (std::size_t j = 0; j < before.size() && j < engine.size(); ++j) {
            if (before[j] == doc.id) m.armed = audio && engine[j]->rec_armed();
        }
        const model::TrackMix* found = snapshot.mix.find(doc.id);
        const model::TrackMix& x = found != nullptr ? *found : none;
        m.gain = gain_of_db(x.gain_db);
        m.vca = vca_factor(snapshot, doc.id);
        m.pan = pan_of(x.pan);
        m.mute = x.mute;
        m.solo = x.solo;
        m.solo_safe = x.solo_safe;
        m.automation = static_cast<uint8_t>(automation_of(x.automation));
        const Track::Monitor mon = !audio ? Track::Monitor::Off
                                   : !input_monitoring_ && m.armed ? Track::Monitor::Off
                                                                   : monitor_of(x.monitor);
        m.monitor = static_cast<uint8_t>(mon);
        if (audio && !x.input.empty()) m.input = x.input.front();
    }
    // Each track's sends at its new row, as apply_sends() would write them.
    // A slot no send holds stays at its zeroed default: no edge reads it.
    for (std::size_t e = 0; e < tracks.size() && e < engine.size(); ++e) {
        for (const model::Send& sd : tracks[e]->sends) {
            const std::size_t k = e * kStripSendSlots + sd.slot;
            const model::SendMix* v = snapshot.mix.find_send(sd.id);
            if (v == nullptr || sd.slot >= kStripSendSlots || k >= plan.send_mix_count) continue;
            PlanSendMix& m = plan.send_mix[k];
            m.level = gain_of_db(v->level_db);
            m.pan = pan_of(v->pan);
            m.follow_pan = v->follow_pan;
            m.mute = v->mute;
            m.pre = v->pre;
        }
    }
}

void PlaybackController::stamp_touched(PlaybackPlan& plan) const {
    const auto& engine = session_.tracks();
    // At the publish, not the build: a gate held for residency can keep a
    // plan back long enough for a touch or a release. One made in the two
    // blocks before adopt_track_mix() reaches the audio thread from then.
    for (std::size_t e = 0; e < plan.track_mix_count && e < engine.size(); ++e) {
        uint8_t held = 0;
        float trim = 1.0f;
        for (std::size_t j = 0; e < pending_order_.size() && atoms_order_ &&
                                j < atoms_order_->size() && j < engine.size();
             ++j) {
            if ((*atoms_order_)[j] == pending_order_[e]) {
                held = engine[j]->touched();
                trim = engine[j]->trim();
            }
        }
        plan.track_mix[e].touched = held;
        plan.track_mix[e].trim = trim;
    }
}

void PlaybackController::adopt_track_mix(const PlaybackPlan& plan) {
    const auto& engine = session_.tracks();
    // A hold is its document track's, as its arm is: read before any
    // engine track's is overwritten, since a swap reads both ways.
    std::vector<uint8_t> held(engine.size(), 0);
    // A track the atomics did not hold yet arrives at 0 dB of trim.
    std::vector<float> trim(engine.size(), 1.0f);
    for (std::size_t e = 0; e < engine.size() && e < adopting_order_.size(); ++e) {
        for (std::size_t j = 0; atoms_order_ && j < atoms_order_->size() && j < engine.size(); ++j) {
            if ((*atoms_order_)[j] == adopting_order_[e]) {
                held[e] = engine[j]->touched();
                trim[e] = engine[j]->trim();
            }
        }
    }
    for (std::size_t e = 0; e < engine.size(); ++e) {
        engine[e]->set_touched_bits(held[e]);
        engine[e]->set_trim(trim[e]);
    }
    for (std::size_t e = 0; e < plan.track_mix_count && e < engine.size(); ++e) {
        const PlanTrackMix& m = plan.track_mix[e];
        Track& t = *engine[e];
        t.set_mix_gain(m.gain);
        t.set_vca_gain(m.vca);
        t.set_mix_pan(m.pan);
        t.set_muted(m.mute);
        t.set_soloed(m.solo);
        t.set_solo_safe(m.solo_safe);
        t.set_automation(static_cast<Track::Automation>(m.automation));
        t.set_rec_armed(m.armed);
        t.set_monitor(static_cast<Track::Monitor>(m.monitor));
        t.set_input(m.input);
        // Its sends before the serial: the audio thread reads them from
        // the atomics once it sees the serial.
        for (uint32_t slot = 0; slot < kStripSendSlots; ++slot) {
            const std::size_t k = e * kStripSendSlots + slot;
            if (k >= plan.send_mix_count) break;
            const PlanSendMix& sm = plan.send_mix[k];
            session_.set_send(static_cast<uint32_t>(e), slot, sm.level, sm.pan, sm.follow_pan,
                              sm.mute, sm.pre);
        }
        t.set_mix_serial(plan.mix_serial);
    }
    atoms_order_ = std::move(adopting_order_);
    adopting_ = nullptr;
    if (deferred_mix_) {
        const model::Snapshot deferred = std::move(*deferred_mix_);
        deferred_mix_.reset();
        apply_mix(deferred);
    }
}

bool PlaybackController::locate(uint64_t frame, std::string& error) {
    if (session_.transport().state() == TransportState::Recording) {
        error = "locate during a take is not supported yet; stop first";
        return false;
    }
    locate_target_ = frame;
    // The transport counts locates applied, and applies every one sent, in
    // order: this one is applied at the count after the last one sent. A
    // request superseded before it is sent keeps the number.
    locate_serial_ = std::max(session_.transport().locates_applied(), sent_serial_) + 1;
    locate_sent_ = false;
    locate_asked_ = std::chrono::steady_clock::now();
    locate_gen_ = serve();
    return true;
}

void PlaybackController::play() {
    session_.set_roll_end(Session::kNoRollEnd);
    play_requested_ = true;
    play_gen_ = serve();
}

bool PlaybackController::play_range(uint64_t from, uint64_t to, std::string& error) {
    if (!locate(from > pre_roll_ ? from - pre_roll_ : 0, error)) return false;
    play();
    // After play(), which clears it. The roll starts only once the locate
    // has landed, so no block rolls toward this end from where it was.
    session_.set_roll_end(to + post_roll_);
    return true;
}

void PlaybackController::record(StartTake start) {
    start_take_ = std::move(start);
    record_requested_ = true;
    record_gen_ = serve();
}

std::string PlaybackController::take_record_error() {
    std::string e;
    e.swap(record_error_);
    return e;
}

void PlaybackController::stop() {
    play_requested_ = false;
    record_requested_ = false;
    session_.stop_playback();
}

// A roll starts once the window is resident and any locate before it has
// been applied, so the first block rolled plays the target.
bool PlaybackController::may_roll(uint64_t generation) const {
    return !pending_ && locate_sent_ && !session_.loop_pending() &&
           session_.reader().resident() >= generation &&
           session_.transport().locates_applied() >= locate_serial_;
}

void PlaybackController::pump() {
    DiskReader& reader = session_.reader();
    PlanExchange& plans = session_.plans();

    // A take is one contiguous span of the timeline: a locate not yet sent
    // when one starts is dropped, and the reader stops protecting its window.
    if (session_.transport().state() == TransportState::Recording && !locate_sent_) {
        locate_sent_ = true;
        locate_serial_ = sent_serial_;
        serve();
    }

    if (pending_) {
        // Rolling, the gate: publish only what is resident. Stopped, nothing
        // is heard, so it goes at once, and play() and record() wait for the
        // window (ADR-0009 §4.4, as amended).
        const bool stopped = session_.transport().state() == TransportState::Stopped;
        const bool ready = reader.resident() >= pending_gen_ ||
                           (stopped && reader.adopted() >= pending_gen_);
        if (ready) reclaim();
        if (ready && plans.can_publish()) {
            PlaybackPlan* const old = plans.current();
            PlaybackPlan* const published = pending_;
            if (pending_mix_serial_ != 0) stamp_touched(*pending_);
            plans.publish(pending_);
            pending_ = nullptr;
            // The audio thread uses this plan's mix until each track is
            // stamped with its serial, but a block that acquired the plan
            // before it reads the atomics: they are written once that
            // block has ended (below). A plan that moves nothing replaces
            // one still waiting, and matches the atomics as they are.
            if (pending_mix_serial_ != 0) {
                adopting_ = published;
                adopting_order_ = pending_order_;
                adopting_blocks_ = plans.blocks();
                pending_mix_serial_ = 0;
            } else {
                adopting_ = nullptr;
                if (deferred_mix_) {
                    const model::Snapshot deferred = std::move(*deferred_mix_);
                    deferred_mix_.reset();
                    apply_mix(deferred);
                }
            }
            playing_report_ = report_;
            playing_continuity_ = pending_continuity_;
            ++published_;
            const uint64_t gen = serve();
            if (old) retired_.push_back({old, gen});
            if (play_requested_) play_gen_ = gen;
            if (record_requested_) record_gen_ = gen;
            if (!locate_sent_) locate_gen_ = gen;
        }
    }

    // Two blocks begun since the publish: the one that may have acquired the
    // plan before it has ended (#162 review B1).
    if (adopting_ != nullptr && plans.blocks() >= adopting_blocks_ + 2) {
        adopt_track_mix(*adopting_);
    }

    // The playing plan at the target is what the locate lands on; a pending
    // edit too large to sit beside it publishes after, at its own gate
    // (ADR-0271).
    if (!locate_sent_ && reader.playing_resident() >= locate_gen_) {
        if (session_.post_locate(locate_target_)) {
            locate_sent_ = true;
            sent_serial_ = locate_serial_;
            last_locate_ms_ = std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - locate_asked_)
                                  .count();
            if (last_locate_ms_ > max_locate_ms_) max_locate_ms_ = last_locate_ms_;
        }
    }

    session_.pump_loop();

    if (play_requested_ && may_roll(play_gen_)) {
        play_requested_ = false;
        session_.play();
    }
    if (record_requested_ && may_roll(record_gen_)) {
        record_requested_ = false;
        std::string why;
        if (!start_take_(why)) record_error_ = why.empty() ? "the take did not start" : why;
    }

    reclaim();
}

uint64_t PlaybackController::oldest_live_epoch() const {
    uint64_t oldest = UINT64_MAX;
    if (const PlaybackPlan* p = session_.plans().current()) oldest = std::min(oldest, p->epoch);
    if (pending_) oldest = std::min(oldest, pending_->epoch);
    for (const Dropped& d : retired_) oldest = std::min(oldest, d.plan->epoch);
    return oldest;
}

void PlaybackController::reclaim() {
    DiskReader& reader = session_.reader();
    for (std::size_t i = 0; i < cancelled_.size();) {
        if (reader.adopted() >= cancelled_[i].generation) {
            destroy_plan(cancelled_[i].plan);
            cancelled_[i] = cancelled_.back();
            cancelled_.pop_back();
        } else {
            ++i;
        }
    }
    const auto may_free = [](void* ctx, const PlaybackPlan* plan) {
        auto* self = static_cast<PlaybackController*>(ctx);
        for (const Dropped& d : self->retired_) {
            if (d.plan == plan) return self->session_.reader().adopted() >= d.generation;
        }
        return true;
    };
    session_.plans().reclaim(may_free, this);
    for (std::size_t i = 0; i < retired_.size();) {
        if (!session_.plans().is_retired(retired_[i].plan)) {
            retired_[i] = retired_.back();
            retired_.pop_back();
        } else {
            ++i;
        }
    }
}

bool PlaybackController::settle(double seconds) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::duration<double>(seconds);
    for (;;) {
        if (!session_.reader().running()) session_.reader().run_pass();
        pump();
        if (!pending_ && locate_sent_ && !play_requested_ && !record_requested_ &&
            !session_.loop_pending()) {
            return true;
        }
        if (std::chrono::steady_clock::now() > deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void PlaybackController::after_deactivate() {
    DiskReader& reader = session_.reader();
    reader.after_deactivate();
    const uint64_t gen = serve();
    if (!reader.running()) reader.run_pass();
    for (int i = 0; i < 2000 && reader.adopted() < gen; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto may_free = [](void* ctx, const PlaybackPlan* plan) {
        auto* self = static_cast<PlaybackController*>(ctx);
        for (const Dropped& d : self->retired_) {
            if (d.plan == plan) return self->session_.reader().adopted() >= d.generation;
        }
        return true;
    };
    session_.plans().reclaim_after_deactivate(may_free, this);
    reclaim();
    // No block runs, so none is on an older plan: blocks() will not advance
    // to let the mix in otherwise.
    if (adopting_ != nullptr) adopt_track_mix(*adopting_);
}

}  // namespace sonora
