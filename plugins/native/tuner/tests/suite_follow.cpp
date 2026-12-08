// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which period is believed and which note is held (tuner_follow.h; ADR-0360
// section 7, "tuner period guard" and "tuner note flap").
//
// - The period guard, on the follower alone: a period away from the one
//   being followed reaches the shifter only once it has persisted; the
//   first frame after a dropout is not taken raw.
// - Voicing with memory, on the detector and the follower together: a tone
//   in noise at the level where the detector's own threshold takes about
//   half of the frames (found by a sweep, so the test does not depend on
//   where exactly that is) is followed without a gap.
// - The note, on the chooser alone and through the processor: vibrato of
//   +-70 cents around a pitch 35 cents sharp of a note crosses the point
//   where the nearest note flips twice a cycle. The note asked for must not.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/tuner.h"
#include "sonora/native/tuner_follow.h"
#include "sonora/native/tuner_pitch.h"
#include "suite_parts.h"
#include "suite_signals.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Suite;
using tuner_test::fmt;

constexpr double kHop = 0.008;

// ---- the period guard ------------------------------------------------------------------

void period_guard(Suite& s) {
    const double t = 240.0;
    {
        // T, T/2, T/2, T: an octave slip of two frames, which a median of
        // three lets through.
        tuner::PitchFollower f;
        f.prepare(kHop);
        for (int i = 0; i < 6; ++i) f.push(true, t, 0.0);
        int wrong = f.tracking() && f.period() == t ? 0 : 1;
        for (double p : {0.5 * t, 0.5 * t, t, t}) {
            f.push(true, p, 0.0);
            wrong += f.period() != t || !f.tracking();
        }
        s.check_le("period guard: T, T/2, T/2, T: frames whose period for the shifter is not T", wrong, 0.0, "frames");
    }
    {
        // A new note is followed, kJumpFrames frames late, and not before.
        tuner::PitchFollower f;
        f.prepare(kHop);
        for (int i = 0; i < 6; ++i) f.push(true, t, 0.0);
        int frames = 0;
        while (frames < 20 && f.period() == t) {
            f.push(true, 0.5 * t, 0.0);
            ++frames;
        }
        s.check("period guard: a period that persists is followed after kJumpFrames frames", frames, tuner::kJumpFrames,
                frames == tuner::kJumpFrames && f.period() == 0.5 * t && f.jumped(), "frames");
    }
    {
        // The dip beside the followed period wins over a first dip an octave
        // up, and keeps the voice through frames the threshold rejects.
        tuner::PitchFollower f;
        f.prepare(kHop);
        for (int i = 0; i < 6; ++i) f.push(true, t, 0.0);
        const bool asked = f.wants_near(true, 0.5 * t) && f.wants_near(false, 0.0) && !f.wants_near(true, 1.01 * t);
        const bool slip = f.push(true, 0.5 * t, 1.01 * t);
        int kept = 0;
        for (int i = 0; i < 40; ++i) kept += f.push(false, 0.0, t);
        s.check("continuity: the dip beside the followed period is taken on an octave slip and on 40 unvoiced frames", kept, 40.0,
                asked && slip && kept == 40 && f.tracking(), "frames");
    }
    {
        // A dropout shorter than the hold keeps the history: the frame after
        // it, 5 % off, is accepted at once and still out-voted by the median.
        tuner::PitchFollower f;
        f.prepare(kHop);
        for (int i = 0; i < 6; ++i) f.push(true, t, 0.0);
        for (int i = 0; i < 3; ++i) f.push(false, 0.0, 0.0);
        const bool held = f.tracking();
        const bool back = f.push(true, 1.05 * t, 0.0);
        const double after = f.period();
        // Past the hold the voice is gone and the next one is confirmed anew.
        int gap = 0;
        while (gap < 40 && f.tracking()) {
            f.push(false, 0.0, 0.0);
            ++gap;
        }
        const bool first = f.push(true, t, 0.0);
        const bool second = f.push(true, t, 0.0);
        const int hold_frames = static_cast<int>(std::floor(tuner::kHoldSeconds / kHop)) + 1;
        s.check("dropout: 3 unvoiced frames keep the period's history; the voice is let go after the hold", gap, hold_frames,
                held && back && after == t && gap == hold_frames && !first && second, "frames");
    }
}

// ---- voicing with memory ---------------------------------------------------------------

struct Voicing {
    int frames = 0, strict = 0, followed = 0, drops = 0;
};

// A 220 Hz voice plus `gain` times unit-RMS noise through the detector and
// the follower as the processor wires them; counted from the first frame
// the follower has a voice.
Voicing follow_in_noise(double fs, const std::vector<float>& tone, const std::vector<float>& noise, double gain) {
    tuner::YinDetector d;
    d.prepare(fs, tuner::kRangeMinHz[1], tuner::kRangeMaxHz[1]);
    tuner::PitchFollower f;
    f.prepare(d.hop_seconds());
    Voicing v;
    for (std::size_t i = 0; i < tone.size(); ++i) {
        if (!d.push(tone[i] + static_cast<float>(gain) * noise[i])) continue;
        const tuner::YinDetector::Result& r = d.result();
        const bool was = f.tracking();
        const double beside = f.wants_near(r.voiced, r.period) ? d.dip_near(f.running(), tuner::kGuardRatio, tuner::kStayAperiodicity) : 0.0;
        const bool got = f.push(r.voiced, r.period, beside);
        if (!was) continue;
        ++v.frames;
        v.strict += r.voiced;
        v.followed += got;
        v.drops += !f.tracking();
    }
    return v;
}

void voicing_memory(Suite& s) {
    const double fs = 48000.0, seconds = 3.0;
    const std::vector<float> tone = tuner_test::voice(fs, seconds, [](double) { return 220.0; }, -12.0);
    std::vector<float> noise = measure::noise(fs, -12.0, seconds, 23u, 1)[0];
    noise.resize(tone.size(), 0.0f);
    double pt = 0.0, pn = 0.0;
    for (std::size_t i = 0; i < tone.size(); ++i) {
        pt += static_cast<double>(tone[i]) * tone[i];
        pn += static_cast<double>(noise[i]) * noise[i];
    }
    const double unit = std::sqrt(pt / std::max(pn, 1e-30));  // noise at the tone's RMS
    // The level where the bare threshold is least sure of itself.
    Voicing at;
    double at_db = 0.0, at_strict = -1.0;
    for (double snr_db = 24.0; snr_db >= -12.0; snr_db -= 1.0) {
        const Voicing v = follow_in_noise(fs, tone, noise, unit * std::pow(10.0, -snr_db / 20.0));
        if (v.frames < 100) continue;
        const double strict = static_cast<double>(v.strict) / v.frames;
        if (at_strict < 0.0 || std::fabs(strict - 0.5) < std::fabs(at_strict - 0.5)) {
            at = v;
            at_db = snr_db;
            at_strict = strict;
        }
    }
    s.check("voicing, 220 Hz voice in white noise: a level where the 0.15 threshold alone takes 15-85 % of the frames", at_strict,
            0.5, at_strict >= 0.15 && at_strict <= 0.85, "", fmt("at %.0f dB signal-to-noise (full band)", at_db));
    const double followed = at.frames > 0 ? static_cast<double>(at.followed) / at.frames : 0.0;
    s.check("voicing with memory, at that level: fraction of frames followed", followed, s.bar("follow.kept_min"),
            followed >= s.bar("follow.kept_min"), "", "bar is a minimum");
    s.check_le("voicing with memory, at that level: times the voice was let go", at.drops, s.bar("follow.drops"), "",
               fmt("%.0f frames", at.frames));
}

// ---- the note ------------------------------------------------------------------------------

// The pitch of the flap case as MIDI: 35 cents above A3 with 5.5 Hz vibrato
// of +-70 cents starting at `phase`.
double flap_midi(double t, double phase) { return 57.35 + 0.70 * std::sin(dsp::kTwoPi * 5.5 * t + phase); }

void note_hold(Suite& s) {
    const unsigned chromatic = tuner::kScaleMasks[0];
    int changes = 0, bare = 0;
    for (double phase : {0.0, 0.5 * dsp::kPi}) {
        tuner::NoteHold h;
        h.prepare(kHop);
        int last = -1, last_bare = -1;
        for (int i = 0; i < 500; ++i) {
            const double t = i * kHop;
            const int n = h.push(flap_midi(t, phase), 0, chromatic);
            const int b = tuner::nearest_note(flap_midi(t, phase), 0, chromatic, last_bare, tuner::kHysteresisSemitones);
            // The first half second is the centre settling (a vibrato that
            // starts at its top starts on the note above).
            if (t >= 0.5) {
                changes += n != last;
                bare += b != last_bare;
            }
            last = n;
            last_bare = b;
        }
        changes += last != 57;
    }
    s.check_le("note under vibrato (+-70 cents at 5.5 Hz, 35 cents sharp of A3), 2 x 3.5 s: note changes, or not A3", changes, 0.0,
               "", fmt("the nearest note with its 0.3 semitone hold alone: %.0f changes", bare));
    {
        // A leap is followed within kLeapFrames frames, a semitone step when
        // the centre arrives (0.157 s for a 0.15 s time constant).
        tuner::NoteHold h;
        h.prepare(kHop);
        for (int i = 0; i < 125; ++i) h.push(60.0, 0, chromatic);
        int leap = 0;
        while (leap < 100 && h.push(62.0, 0, chromatic) != 62) ++leap;
        for (int i = 0; i < 125; ++i) h.push(62.0, 0, chromatic);
        int step = 0;
        while (step < 100 && h.push(63.0, 0, chromatic) != 63) ++step;
        s.check("note: a 2 semitone leap is followed within kLeapFrames frames, a 1 semitone step within 0.2 s", leap + 1,
                tuner::kLeapFrames, leap + 1 <= tuner::kLeapFrames && (step + 1) * kHop <= 0.2, "frames",
                fmt("the step: %.0f ms", (step + 1) * kHop * 1000.0));
    }
    {
        // The first frame of a leap: the old note is returned and said to be
        // pending, so the processor holds its correction instead of pulling
        // the new pitch the whole leap back (-280 cents for a hop at an A3
        // to C4 step). A frame back near the centre ends it.
        tuner::NoteHold h;
        h.prepare(kHop);
        for (int i = 0; i < 125; ++i) h.push(57.25, 0, chromatic);
        const int first = h.push(60.25, 0, chromatic);
        const bool pending = h.leaping();
        h.push(57.3, 0, chromatic);
        const bool after = h.leaping();
        s.check("note: the first frame of a leap is pending (old note, leaping), a frame back at the centre ends it", pending && !after ? 1.0 : 0.0,
                1.0, first == 57 && pending && !after, "bool");
    }
    {
        // A note the scale no longer has is left at once, dwell or not.
        tuner::NoteHold h;
        h.prepare(kHop);
        const int before = h.push(61.0, 0, chromatic);
        const int after = h.push(61.0, 0, tuner::kScaleMasks[1]);
        s.check("note: a key or scale change is not held back by the dwell", after, 60.0, before == 61 && (after == 60 || after == 62), "");
    }
}

// The same case through the processor, hard retune: the output's pitch in
// 40 ms frames every 10 ms, from 1 s on.
void processor_flap(Suite& s) {
    const double fs = 48000.0, note_hz = 220.0;
    const std::vector<float> x = tuner_test::voice(fs, 3.2, [](double t) { return 440.0 * std::pow(2.0, (flap_midi(t, 0.0) - 69.0) / 12.0); }, -12.0);
    auto p = s.make();
    measure::apply(*p, {{"range", 1.0f}, {"speed", 0.0f}, {"amount", 100.0f}, {"scale", 0.0f}, {"key", 0.0f}});
    p->prepare(fs, 128, 1);
    const std::vector<float> y = measure::render(*p, Chans(1, x))[0];
    const auto win = static_cast<std::size_t>(0.04 * fs), step = static_cast<std::size_t>(0.01 * fs);
    std::vector<double> off;
    for (std::size_t from = static_cast<std::size_t>(1.0 * fs); from + win <= std::min(y.size(), x.size()); from += step)
        off.push_back(tuner_test::cents(tuner_test::est_hz(y, from, win, fs, note_hz), note_hz));
    int far = 0;
    double worst = 0.0;
    for (double e : off) {
        far += std::fabs(e) > 50.0;
        worst = std::max(worst, std::fabs(e));
    }
    // One vibrato cycle is 18 frames.
    double worst_median = 0.0;
    for (std::size_t i = 0; i + 18 <= off.size(); i += 18) {
        std::vector<double> cycle(off.begin() + static_cast<std::ptrdiff_t>(i), off.begin() + static_cast<std::ptrdiff_t>(i + 18));
        std::sort(cycle.begin(), cycle.end());
        worst_median = std::max(worst_median, std::fabs(0.5 * (cycle[8] + cycle[9])));
    }
    s.check_le("note flap, processor, hard retune, same vibrato: 40 ms frames nearer another note than A3", far, s.bar("flap.far_frames"),
               "frames", fmt("of %.0f; worst frame %.1f cents from A3", static_cast<double>(off.size()), worst));
    s.check_le("note flap, same: worst median pitch of a vibrato cycle against A3", worst_median, s.bar("flap.cycle_cents"), "cents");
}

}  // namespace

void tuner_follow(Suite& s) {
    period_guard(s);
    voicing_memory(s);
    note_hold(s);
    processor_flap(s);
}

}  // namespace sonora::native::suites
