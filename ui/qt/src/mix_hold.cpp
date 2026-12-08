// SPDX-License-Identifier: GPL-3.0-or-later
//
// A hand on a pan, and what ends or cancels a hold. See mix_model.h.
//
// While a pan is held the engine hears Touch, Move and Release and the
// document is not touched: no operation, no replication, no window-wide sync
// per move (messages.h: "the end of the gesture is saved with the model's
// SetMix"). The value lives in pan_value_ and the strip shows it through
// panHeld. The release is one SetMix, none when the pan ended where it began
// and none where a lane in Write, Touch or Latch holds the pass.
//
// A pan is not a group-linked attribute (groups link Volume, Mute, Solo and
// Arm, ADR-0041), so it has no members to follow; the fader's hold does.
#include <algorithm>
#include <cmath>

#include "automation_edit.h"
#include "fader_taper.h"
#include "mix_model.h"
#include "session_model.h"

namespace sonora::ui {

namespace {
enum WheelKind { kWheelNone = 0, kWheelPan = 1, kWheelFader = 2 };
}

void MixModel::beginPan(int track, int modifiers) {
    if (!live(track) || track >= session_.trackCount()) return;
    if (pan_track_ != kNoRide) dropPan("A second pan press arrived while one was held");
    pan_track_ = track;
    pan_scope_ = scopeFor(modifiers);
    pan_cancelled_ = kNoRide;
    pan_id_ = session_.trackId(track);
    pan_generation_ = session_.sessionGeneration();
    pan_value_ = pan_from_ = session_.stripPan(track);
    pan_wrote_ = false;
    sender_(static_cast<uint32_t>(track), api::ParamId::Pan, pan_value_, api::Gesture::Touch);
}

void MixModel::endPan(int track) {
    if (track == pan_cancelled_) pan_cancelled_ = kNoRide;
    if (pan_track_ == kNoRide || track != pan_track_ || !panStillHolds()) return;
    const float value = pan_value_;
    // A pass the transport outlived (stopped before the release) is the static.
    const bool wrote = pan_wrote_ && writes(track);
    pan_track_ = kNoRide;
    pan_id_ = 0;
    if (!live(track) || track >= session_.trackCount()) return;
    sender_(static_cast<uint32_t>(track), api::ParamId::Pan, value, api::Gesture::Release);
    emit panHeld(track, false, value);
    if (wrote || std::fabs(value - pan_from_) < 0.001f) return;
    std::string why;
    const bool ok = session_.controller().set_pan(track, value, why, pan_scope_);
    session_.reportEdit(ok, why);
    // The document refused it, so the engine goes back to what the document
    // holds, which is what the strip now shows.
    if (!ok) {
        sender_(static_cast<uint32_t>(track), api::ParamId::Pan, session_.stripPan(track),
                api::Gesture::Release);
    }
}

void MixModel::panDrag(int track, qreal dx, qreal width, bool fine, int modifiers) {
    const qreal w = fine ? width * 10.0 : width;
    if (track == pan_cancelled_) return;
    if (track != pan_track_ || pan_track_ == kNoRide) {
        // No hand on it: a keyboard or surface nudge is a SetMix of its own.
        session_.panDrag(track, dx, w, modifiers);
        return;
    }
    if (w <= 0 || !panStillHolds()) return;
    if (!live(track)) {
        dropPan("The engine lost the track whose pan was held");
        return;
    }
    // A step the clamp turns into none (hard over, pushed further) is no
    // Move: a lane in Write would record the same value again.
    const float next = pan_drag(pan_value_, static_cast<float>(dx), static_cast<float>(w));
    if (next == pan_value_) return;
    pan_value_ = next;
    pan_wrote_ = pan_wrote_ || writes(track);
    sender_(static_cast<uint32_t>(track), api::ParamId::Pan, next, api::Gesture::Move);
    emit panHeld(track, true, next);
}

bool MixModel::panStillHolds() {
    if (session_.sessionGeneration() != pan_generation_) {
        dropPan("The session was replaced while a pan was held");
        return false;
    }
    if (session_.trackIndex(pan_id_) != pan_track_) {
        dropPan("The track whose pan was held moved or is gone");
        return false;
    }
    return true;
}

void MixModel::dropPan(const std::string& why) {
    // The Touch went to an engine index; that index gets its Release, or
    // the track stays touched and the engine keeps writing the held value.
    const int index = pan_track_;
    const float held = pan_value_;
    pan_track_ = kNoRide;
    pan_id_ = 0;
    if (live(index)) {
        const float value = index < session_.trackCount() ? session_.stripPan(index) : held;
        sender_(static_cast<uint32_t>(index), api::ParamId::Pan, value, api::Gesture::Release);
    }
    emit panHeld(index, false, held);
    if (!why.empty()) session_.reportEdit(false, why);
}

// --- the wheel ---

bool MixModel::wheelClaim(int track, int kind, int modifiers) {
    if (wheel_kind_ != kWheelNone && (wheel_kind_ != kind || wheel_track_ != track)) endWheel();
    if (wheel_kind_ == kWheelNone) {
        // A mouse hold on the strip is not the wheel's to take over.
        if (pan_track_ != kNoRide || ride_track_ != kNoRide) return false;
        if (kind == kWheelPan) beginPan(track, modifiers);
        else beginRide(track, modifiers);
        const bool held = kind == kWheelPan ? pan_track_ == track : ride_track_ == track;
        if (!held) return true;   // no live path: the step is a SetMix, as a keyboard nudge is
        wheel_kind_ = kind;
        wheel_track_ = track;
    }
    wheel_last_ns_ = nowNs();
    wheel_timer_.start(kWheelHoldMs);
    return true;
}

void MixModel::wheelPan(int track, qreal dx, qreal width, bool fine, int modifiers) {
    if (!wheelClaim(track, kWheelPan, modifiers)) return;
    panDrag(track, dx, width, fine, modifiers);
}

void MixModel::wheelRide(int track, qreal dy, qreal travel, bool fine, int modifiers) {
    // Refused before the claim: its no-live-path fallback would save a static.
    if (!trimMode(track) && readOwnsFader(track)) {
        refuseFaderEdit(track);
        return;
    }
    if (!wheelClaim(track, kWheelFader, modifiers)) return;
    if (ride_track_ == track) ride(track, dy, travel, fine);
    else session_.faderDrag(track, dy, travel, fine, modifiers);
}

void MixModel::endWheel() {
    const int kind = wheel_kind_;
    const int track = wheel_track_;
    wheel_kind_ = kWheelNone;
    wheel_track_ = kNoRide;
    wheel_timer_.stop();
    if (kind == kWheelPan) endPan(track);
    else if (kind == kWheelFader) endRide(track);
}

void MixModel::wheelTick() {
    if (wheel_kind_ == kWheelNone) return;
    const uint64_t quiet = static_cast<uint64_t>(kWheelHoldMs) * 1000000ull;
    const uint64_t since = nowNs() - wheel_last_ns_;
    if (since >= quiet) {
        endWheel();
        return;
    }
    wheel_timer_.start(static_cast<int>((quiet - since) / 1000000ull) + 1);
}

// --- Escape ---

bool MixModel::cancelHold() {
    const bool wheel = wheel_kind_ != kWheelNone;
    wheel_kind_ = kWheelNone;
    wheel_track_ = kNoRide;
    wheel_timer_.stop();
    bool held = false;
    if (pan_track_ != kNoRide) {
        held = true;
        const int track = pan_track_;
        if (panStillHolds()) {
            pan_track_ = kNoRide;
            pan_id_ = 0;
            if (live(track)) {
                sender_(static_cast<uint32_t>(track), api::ParamId::Pan, pan_from_,
                        api::Gesture::Move);
                sender_(static_cast<uint32_t>(track), api::ParamId::Pan, pan_from_,
                        api::Gesture::Release);
            }
            emit panHeld(track, false, pan_from_);
            // The press goes on after Escape; its moves must not become edits.
            if (!wheel) pan_cancelled_ = track;
        }
    }
    if (ride_track_ != kNoRide) {
        held = true;
        cancelRide();
    }
    return held;
}

void MixModel::cancelRide() {
    const int track = ride_track_;
    if (!rideStillHolds()) return;   // dropped, with its own Release
    const float from = ride_from_db_;
    if (live(track)) {
        if (ride_touched_) {
            if (!ride_trim_) latch(track, from);
            sendLive(track, from, api::Gesture::Move);
            sendLive(track, from, api::Gesture::Release);
        }
        for (RidePeer& p : ride_peers_) {
            if (!p.touched || !live(p.index)) continue;
            const float g = fader_linear_gain(p.from_db);
            sender_(static_cast<uint32_t>(p.index), api::ParamId::Gain, g, api::Gesture::Move);
            sender_(static_cast<uint32_t>(p.index), api::ParamId::Gain, g, api::Gesture::Release);
        }
    } else if (ride_db_ != from) {
        session_.setGain(track, from, scopeModifiers(ride_scope_));   // every step was a SetMix
    }
    const bool trim = ride_trim_;
    ride_track_ = kNoRide;
    ride_id_ = 0;
    ride_sent_live_ = false;
    ride_touched_ = false;
    ride_trim_ = false;
    ride_peers_.clear();
    refreshFaderLanes();
    emit rideChanged();
    if (trim) emit trimsChanged();
}

}  // namespace sonora::ui
