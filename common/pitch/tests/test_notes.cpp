// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0360 section 2.3: the centre and the notes. A vibrato never splits a
// note; steps, re-articulations and voiced onsets do.
#include <algorithm>
#include <cmath>

#include "note_fixtures.h"
#include "pitch_singer.h"
#include "sonora/pitch/pyin_tracker.h"

using namespace sonora::pitch;
using namespace pitchtest;

namespace {

double at_s(std::size_t sample) { return double(sample) / kFixtureRate; }

int test_vibrato_never_splits() {
    int cases = 0, split = 0;
    double worst_centre = 0.0;
    for (const double hz : {4.5, 5.0, 5.5, 6.0, 6.5, 7.0})
        for (const double depth : {30.0, 60.0, 100.0, 150.0})
            for (int phase = 0; phase < 8; ++phase)
                for (const double seconds : {0.3, 0.6, 1.5, 4.0}) {
                    const Take t = take(seconds, [&](double s) { return vib(s, hz, depth, phase * kPi / 4.0); });
                    VoiceAnalysis a;
                    std::string why;
                    CHECK(analyse(t, a, why));
                    ++cases;
                    if (a.notes.size() != 1) {
                        if (++split <= 12)
                            std::fprintf(stderr, "split: %.1f Hz %.0f c phase %d %.1f s -> %zu notes\n", hz,
                                         depth, phase, seconds, a.notes.size());
                        continue;
                    }
                    if (seconds >= 0.6 && depth <= 100.0)
                        for (std::size_t i = 0; i + 1 < a.centre_cents.size(); ++i)
                            worst_centre = std::max(worst_centre, std::fabs(double(a.centre_cents[i])));
                }
    std::fprintf(stderr, "vibrato: %d of %d cases split; centre within %.1f cents (<=100 c, >=0.6 s)\n",
                 split, cases, worst_centre);
    CHECK(split == 0);
    CHECK(worst_centre < 8.0);
    return 0;
}

// A short sung note is often an arch: it rises, turns and falls inside
// 150 ms. The boxes' reach is longer than such a note, and the odd
// reflection at its ends used to push the centre away from what was sung,
// so the correction aimed past the note (up to 80 cents on a real take).
// The centre of so short a note is its own median.
int test_short_note_centre() {
    for (const double height : {40.0, 80.0, -60.0}) {
        std::vector<double> x;
        for (std::size_t i = 0; i < 30; ++i) {
            const double u = (double(i) - 14.5) / 14.5;
            x.push_back(-900.0 + height * (1.0 - u * u) + (i < 15 ? 0.3 * height * u : 0.0));
        }
        const detail::NoteShape s = detail::describe_note(x, NoteConfig{}, 0.005);
        const std::vector<double> steady(x.begin() + long(s.attack), x.end() - long(s.release));
        CHECK(steady.size() >= 8);
        const double sung = detail::median_of(steady);
        std::fprintf(stderr, "short arch %+.0f: median %.1f, sung %.1f\n", height, s.median_cents, sung);
        CHECK(std::fabs(s.median_cents - sung) < 1.0);
        CHECK(s.drift_cents == 0.0);
    }
    return 0;
}

int test_figures() {
    const Take t = take(2.0, [](double s) { return -30.0 + 20.0 * s + vib(s, 5.5, 40.0, 1.0); });
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(t, a, why));
    CHECK(a.notes.size() == 1);
    const VoiceNote& n = a.notes[0];
    std::fprintf(stderr, "figures: median %.1f drift %.1f depth %.1f rate %.2f\n", n.median_cents,
                 n.drift_cents, n.vibrato_depth_cents, n.vibrato_rate_hz);
    CHECK(std::fabs(n.median_cents + 10.0) < 4.0);
    CHECK(std::fabs(n.drift_cents - 40.0) < 6.0);
    CHECK(std::fabs(n.vibrato_depth_cents - 40.0) < 3.0);
    CHECK(std::fabs(n.vibrato_rate_hz - 5.5) < 0.15);
    CHECK(n.start == 0 && n.attack_end == 0 && n.release_start == n.end);
    // A straight note has no vibrato, and none is made up.
    CHECK(analyse(take(1.0, [](double) { return 7.0; }), a, why));
    CHECK(a.notes[0].vibrato_rate_hz == 0.0 && a.notes[0].vibrato_depth_cents == 0.0);
    return 0;
}

int test_steps() {
    VoiceAnalysis a;
    std::string why;
    // A semitone, legato, both sides with vibrato.
    CHECK(analyse(take(1.4, [](double s) { return (s < 0.7 ? 0.0 : 100.0) + vib(s, 5.5, 40.0); }), a, why));
    CHECK(a.notes.size() == 2);
    CHECK(a.notes[0].end == a.notes[1].start);
    CHECK(std::fabs(at_s(a.notes[0].end) - 0.7) < 0.05);
    CHECK(std::fabs(a.notes[0].median_cents) < 12.0);
    CHECK(std::fabs(a.notes[1].median_cents - 100.0) < 12.0);
    // Under the 60 cents: one note.
    CHECK(analyse(take(1.4, [](double s) { return s < 0.7 ? 0.0 : 45.0; }), a, why));
    CHECK(a.notes.size() == 1);
    // A legato run, up and down, down to notes shorter than the widest split
    // window: steps the same way then share one stretch over the threshold.
    for (const double length : {0.2, 0.23, 0.3, 0.5}) {
        const double steps[] = {0.0, 200.0, 400.0, 500.0, 300.0};
        CHECK(analyse(take(5 * length, [&](double s) { return steps[std::min(4, int(s / length))]; }), a, why));
        std::fprintf(stderr, "run of %.0f ms notes: %zu of 5 found\n", length * 1000.0, a.notes.size());
        CHECK(a.notes.size() == 5);
        for (std::size_t k = 0; k < 5; ++k) CHECK(std::fabs(a.notes[k].median_cents - steps[k]) < 15.0);
    }
    return 0;
}

int test_glide() {
    // A scoop of 300 cents over the first 80 ms is the note's attack.
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(take(1.0, [](double s) { return s < 0.08 ? -300.0 * (1.0 - s / 0.08) : 0.0; }), a, why));
    CHECK(a.notes.size() == 1);
    CHECK(std::fabs(at_s(a.notes[0].attack_end) - 0.08) < 0.015);
    CHECK(std::fabs(a.notes[0].median_cents) < 2.0);
    CHECK(a.notes[0].release_start == a.notes[0].end);
    return 0;
}

int test_onsets() {
    VoiceAnalysis a;
    std::string why;
    const auto flat = [](double) { return 0.0; };
    // Silence between two notes: two notes with a gap.
    CHECK(analyse(take(1.0, flat, [](double s) { return s < 0.4 || s > 0.5; }), a, why));
    CHECK(a.notes.size() == 2 && a.notes[0].end < a.notes[1].start);
    // The same pitch re-struck, voiced throughout: a 20 dB dip.
    CHECK(analyse(take(1.0, flat, {}, [](double s) { return s > 0.48 && s < 0.52 ? 0.03 : 0.3; }), a, why));
    CHECK(a.notes.size() == 2);
    CHECK(std::fabs(at_s(a.notes[0].end) - 0.5) < 0.04);
    // A 3 dB swell is not an onset.
    CHECK(analyse(take(1.0, flat, {}, [](double s) { return 0.3 * (s < 0.5 ? 1.0 : 1.41); }), a, why));
    CHECK(a.notes.size() == 1);
    // A 15 ms tracking dropout, the audio carrying on, is bridged.
    Take dropout = take(1.0, flat, [](double s) { return s < 0.5 || s > 0.515; });
    std::fill(dropout.mono.begin(), dropout.mono.end(), 0.3f);
    CHECK(analyse(dropout, a, why));
    CHECK(a.notes.size() == 1);
    return 0;
}

int test_faults_and_refusals() {
    VoiceAnalysis a;
    std::string why;
    // 40 ms an octave up is the tracker's fault, not a note.
    CHECK(analyse(take(1.0, [](double s) { return s > 0.5 && s < 0.54 ? 1200.0 : 0.0; }), a, why));
    CHECK(a.notes.size() == 1 && std::fabs(a.notes[0].median_cents) < 2.0);
    CHECK(!analyse(take(1.0, [](double) { return 0.0; }, [](double) { return false; }), a, why));
    CHECK(!why.empty());
    CHECK(!analyse(take(1.0, [](double) { return 0.0; }, [](double s) { return s < 0.05; }), a, why));
    return 0;
}

struct Buffer {
    std::vector<float> samples;
    double sample_rate = 0.0;
};

// The synthetic singer through pYIN: Klatt vowels, so the level swings with
// the 90 cent vibrato as harmonics cross the formants.
int test_sung_line() {
    std::vector<pitchsinger::SungNote> line;
    for (const double midi : {55.0, 57.0, 60.0, 62.0, 64.0, 67.0}) {
        pitchsinger::SungNote n;
        n.midi = midi;
        n.seconds = 0.9;
        n.vibrato_cents = 90.0;
        n.vowel = pitchsinger::vowel_a_klatt();
        line.push_back(n);
        n.vowel = pitchsinger::vowel_i_klatt();
        n.seconds = 0.4;
        line.push_back(n);
    }
    const auto sung = pitchsinger::sing_into<Buffer>(line, kFixtureRate, 7, 0.12);
    Contour c;
    std::string why;
    CHECK(PyinTracker().track(sung.audio.samples, kFixtureRate, c, why));
    VoiceAnalysis a;
    CHECK(detail::analyse_contour(sung.audio.samples, c, {}, a, why));
    std::fprintf(stderr, "sung line: %zu notes for %zu sung\n", a.notes.size(), line.size());
    CHECK(a.notes.size() == line.size());
    for (std::size_t k = 0; k < line.size(); ++k)
        CHECK(std::fabs(a.notes[k].median_cents - 100.0 * (line[k].midi - 69.0)) < 25.0);

    // analyse_voice is this plus the marks, and refuses exactly when they do.
    PitchMarks marks;
    std::string marks_why;
    const bool marked = find_pitch_marks(sung.audio.samples, c, {}, marks, marks_why);
    VoiceAnalysis whole;
    CHECK(analyse_voice(sung.audio.samples, kFixtureRate, {}, whole, why) == marked);
    if (marked) {
        CHECK(whole.notes.size() == a.notes.size() && whole.centre_cents == a.centre_cents);
    } else {
        CHECK(why == marks_why && whole.notes.empty());
    }
    return 0;
}

}  // namespace

int main() {
    if (int r = test_vibrato_never_splits()) return r;
    if (int r = test_short_note_centre()) return r;
    if (int r = test_figures()) return r;
    if (int r = test_steps()) return r;
    if (int r = test_glide()) return r;
    if (int r = test_onsets()) return r;
    if (int r = test_faults_and_refusals()) return r;
    if (int r = test_sung_line()) return r;
    std::puts("pitch_notes ok");
    return 0;
}
