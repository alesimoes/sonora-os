// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the tuner does with the detector's frames before any of it reaches
// the shifter (ADR-0360 section 1). The detector is wrong often enough on a
// real voice (raw pitch accuracy 0.917 on vocadito,
// brain/research/native-tuner-eval.md) that this decides the sound: a wrong
// period makes grains of half a cycle, a flipping voicing decision ends and
// restarts the correction, a note chosen from the instantaneous pitch flaps
// under vibrato. Two small blocks, header-only so the suite drives each on
// its own (tests/suite_follow.cpp); both run on an audio thread, hold a few
// numbers, and never allocate.
//
// - PitchFollower: which period is believed. A period is accepted when it
//   is continuous with the last one, or once it has persisted. Voicing has
//   memory: entered on the detector's threshold, kept while the period that
//   is being followed is still a dip of the difference function, however
//   shallow (the caller asks YinDetector::dip_near()).
// - NoteHold: which note the voice is pulled to. Chosen from a smoothed
//   centre of the pitch, so vibrato around a note off its centre does not
//   cross into the next one twice a cycle, and held for a minimum time.
#pragma once

#include <algorithm>
#include <cmath>

#include "sonora/native/tuner.h"
#include "sonora/native/tuner_pitch.h"
#include "sonora/rt.h"

namespace sonora::native::tuner {

// A followed voice stays voiced while the dip beside its period is under
// this (YIN's d'); it is entered at the detector's own threshold, 0.15.
// Frames near one threshold flip, and every flip was a release and a new
// onset.
constexpr double kStayAperiodicity = 0.30;
// A period within this fraction of the last accepted one is the same voice
// moving (316 cents in one 8 ms frame is beyond any glide); one further off
// is an octave slip or a new note, and is believed after kJumpFrames frames
// that agree with each other.
constexpr double kGuardRatio = 0.20;
constexpr int kJumpFrames = 4;
// The note is chosen from the pitch smoothed by this time constant: a 5.5 Hz
// vibrato comes through at a fifth of its depth.
constexpr double kCentreSeconds = 0.15;
// A note once chosen is kept at least this long.
constexpr double kDwellSeconds = 0.08;
// The pitch this far from its smoothed centre for kLeapFrames frames is a
// new note, not vibrato (a wide one is +-1 semitone): the centre starts
// again from it, so a leap is not dragged back toward the old note for
// the time the smoothing would take to arrive.
constexpr double kLeapSemitones = 1.2;
constexpr int kLeapFrames = 2;

class PitchFollower {
public:
    void prepare(double hop_seconds) noexcept {
        hop_s_ = hop_seconds;
        reset();
    }

    void reset() noexcept {
        tracking_ = jumped_ = false;
        run_ = n_ = cand_n_ = 0;
        gap_s_ = 0.0;
        last_ = cand_ = 0.0;
    }

    // A voice is being followed (through gaps up to kHoldSeconds).
    bool tracking() const noexcept { return tracking_; }
    // The last push() accepted a period away from the one before it.
    bool jumped() const noexcept { return jumped_; }

    // Whether push() can use a dip beside the followed period for this
    // frame, and where to look for it: the caller then passes
    // YinDetector::dip_near(running(), kGuardRatio, kStayAperiodicity).
    // False on the ordinary frame (voiced, continuous), which costs nothing
    // more than it did.
    bool wants_near(bool voiced, double period) const noexcept {
        return tracking_ && !(voiced && continuous(period, last_));
    }
    double running() const noexcept { return last_; }

    // The period for the shifter: the median of the last three accepted
    // ones (one odd frame inside the guard never reaches it). Kept through
    // a gap, so the first frame after a dropout is not taken raw.
    double period() const noexcept {
        if (n_ >= 3) return std::max(std::min(h_[0], h_[1]), std::min(std::max(h_[0], h_[1]), h_[2]));
        return n_ > 0 ? h_[n_ - 1] : 0.0;
    }

    // One detector frame. `beside`: the dip beside running(), 0 for none or
    // not asked. True when the frame gave a period that is believed;
    // period() is then current.
    bool push(bool voiced, double period, double beside) noexcept SONORA_RT {
        jumped_ = false;
        const double p = tracking_ ? follow(voiced, period, beside) : confirm(voiced, period);
        if (p > 0.0) {
            store(p);
            last_ = p;
            gap_s_ = 0.0;
            return true;
        }
        if (tracking_) {
            gap_s_ += hop_s_;
            if (gap_s_ > kHoldSeconds) reset();
        }
        return false;
    }

private:
    static bool continuous(double a, double b) noexcept { return std::fabs(a - b) <= kGuardRatio * b; }

    void store(double p) noexcept {
        if (n_ < 3) {
            h_[n_++] = p;
        } else {
            h_[0] = h_[1];
            h_[1] = h_[2];
            h_[2] = p;
        }
    }

    // No voice yet: kConfirmFrames voiced frames in a row that agree (a
    // false positive on noise is isolated, and two of them do not agree).
    double confirm(bool voiced, double period) noexcept {
        if (!voiced) {
            run_ = 0;
            return 0.0;
        }
        if (run_ > 0 && !continuous(period, last_)) run_ = 0;
        if (run_ == 0) n_ = 0;
        if (++run_ >= kConfirmFrames) {
            tracking_ = true;
            return period;
        }
        store(period);
        last_ = period;
        return 0.0;
    }

    double follow(bool voiced, double period, double beside) noexcept {
        const bool away = voiced && !continuous(period, last_);
        if (!away) {
            cand_n_ = 0;
        } else {
            cand_n_ = cand_n_ > 0 && continuous(period, cand_) ? cand_n_ + 1 : 1;
            cand_ = period;
            if (cand_n_ >= kJumpFrames) {
                // It persisted: a new note. The history is of the old one.
                cand_n_ = 0;
                n_ = 0;
                jumped_ = true;
                return period;
            }
        }
        if (voiced && !away) return period;
        return beside > 0.0 && continuous(beside, last_) ? beside : 0.0;
    }

    double hop_s_ = 0.008, gap_s_ = 0.0, last_ = 0.0, cand_ = 0.0;
    double h_[3] = {0.0, 0.0, 0.0};
    int run_ = 0, n_ = 0, cand_n_ = 0;
    bool tracking_ = false, jumped_ = false;
};

class NoteHold {
public:
    void prepare(double hop_seconds) noexcept {
        hop_s_ = hop_seconds;
        alpha_ = 1.0 - std::exp(-hop_seconds / kCentreSeconds);
        reset();
    }

    // The next note starts from the nearest, not from the last.
    void reset() noexcept {
        note_ = -1;
        have_ = false;
        leap_n_ = 0;
        held_s_ = 0.0;
    }

    int note() const noexcept { return note_; }
    // The last pitch was far from the centre and a leap may be under way:
    // the note returned is the old one, not one to pull the voice to.
    bool leaping() const noexcept { return leap_n_ > 0; }
    double centre() const noexcept { return centre_; }

    // One believed frame's pitch (fractional MIDI). Returns the note.
    int push(double midi, int tonic, unsigned mask) noexcept SONORA_RT {
        if (!have_) {
            centre_ = midi;
            have_ = true;
        } else {
            centre_ += alpha_ * (midi - centre_);
            leap_n_ = std::fabs(midi - centre_) > kLeapSemitones ? leap_n_ + 1 : 0;
            if (leap_n_ >= kLeapFrames) {
                centre_ = midi;
                note_ = -1;
                leap_n_ = 0;
            }
        }
        held_s_ += hop_s_;
        // A note the key or scale no longer has is left at once: that
        // change is the operator's, and the correction eases it.
        if (note_ < 0 || held_s_ >= kDwellSeconds || !in_scale(note_, tonic, mask)) {
            const int n = nearest_note(centre_, tonic, mask, note_, kHysteresisSemitones);
            if (n != note_) {
                note_ = n;
                held_s_ = 0.0;
            }
        }
        return note_;
    }

private:
    double hop_s_ = 0.008, alpha_ = 1.0, centre_ = 0.0, held_s_ = 0.0;
    int note_ = -1, leap_n_ = 0;
    bool have_ = false;
};

}  // namespace sonora::native::tuner
