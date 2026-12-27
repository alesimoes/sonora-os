// SPDX-License-Identifier: GPL-3.0-or-later
//
// PlaybackController's track mix rows: built into a plan, stamped at the
// publish, written to the atomics once the plan plays (ADR-0023 §4).
#include <vector>

#include "playback_mix_convert.h"
#include "sonora/playback_controller.h"

namespace sonora {

using playback_mix::automation_of;
using playback_mix::monitor_of;
using playback_mix::pan_of;
using playback_mix::strip_word;
using playback_mix::vca_factor;

uint32_t PlaybackController::input_of(const model::TrackMix& mix, uint32_t fallback) const {
    if (mix.input.empty()) return fallback;
    return interfaces_.global_input(mix.input_unit, mix.input.front());
}

uint32_t PlaybackController::right_input_of(const model::TrackMix& mix) const {
    if (mix.input.size() < 2) return Track::kNoInput;
    return interfaces_.global_input(mix.input_unit, mix.input[1]);
}

void PlaybackController::set_devices(std::vector<DeviceLatency> devices) {
    devices_ = std::move(devices);
    limits_.devices = devices_.empty() ? nullptr : devices_.data();
    limits_.device_count = static_cast<uint32_t>(devices_.size());
    limits_.max_device_pad_frames = session_.config().playback.max_device_pad_frames;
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
        m.filters = t.filters();
        m.pan = t.pan();
        m.mute = t.muted();
        m.solo = false;
        m.solo_safe = t.solo_safe();
        m.armed = false;
        m.monitor = static_cast<uint8_t>(t.monitor());
        m.automation = static_cast<uint8_t>(t.automation());
        m.input = static_cast<uint32_t>(e);
        m.input_right = Track::kNoInput;
        m.capture_width = 1;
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
        m.filters = audio ? strip_word(x) : 0;
        m.pan = pan_of(x.pan);
        m.mute = x.mute;
        m.solo = x.solo;
        m.solo_safe = x.solo_safe;
        m.automation = static_cast<uint8_t>(automation_of(x.automation));
        const Track::Monitor mon = !audio ? Track::Monitor::Off
                                   : !input_monitoring_ && m.armed ? Track::Monitor::Off
                                                                   : monitor_of(x.monitor);
        m.monitor = static_cast<uint8_t>(mon);
        if (audio) {
            m.input = input_of(x, static_cast<uint32_t>(e));
            m.input_right = right_input_of(x);
            m.capture_width = playback_mix::capture_width_of(doc);
        }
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
        for (std::size_t j = 0; e < pending_order_.size() && atoms_order_ &&
                                j < atoms_order_->size() && j < engine.size();
             ++j) {
            if ((*atoms_order_)[j] == pending_order_[e]) {
                held = engine[j]->touched();
            }
        }
        plan.track_mix[e].touched = held;
    }
}

void PlaybackController::adopt_track_mix(const PlaybackPlan& plan) {
    const auto& engine = session_.tracks();
    // A hold is its document track's, as its arm is: read before any
    // engine track's is overwritten, since a swap reads both ways.
    std::vector<uint8_t> held(engine.size(), 0);
    for (std::size_t e = 0; e < engine.size() && e < adopting_order_.size(); ++e) {
        for (std::size_t j = 0; atoms_order_ && j < atoms_order_->size() && j < engine.size(); ++j) {
            if ((*atoms_order_)[j] == adopting_order_[e]) {
                held[e] = engine[j]->touched();
            }
        }
    }
    for (std::size_t e = 0; e < engine.size(); ++e) {
        engine[e]->set_touched_bits(held[e]);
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
        t.set_inputs(m.input, m.input_right, m.capture_width);
        t.set_filters(m.filters);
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

}  // namespace sonora
