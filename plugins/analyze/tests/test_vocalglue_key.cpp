// SPDX-License-Identifier: GPL-3.0-or-later
//
// Key and scale from audio (ADR-0313 §2, plan §7): triad progressions in all
// 24 keys through the mix vote (exact key >= 22 of 24 is the plan's bar; the
// pass is expected to get all 24), the singer's pitch-class vote, the
// combination rules, the tuning offset, a silent mix and a cancel.
#include <atomic>
#include <cmath>
#include <cstdio>

#include "key_scale.h"
#include "note_segmenter.h"
#include "vocalglue_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::vgtest;
namespace vg = sonora::analyze::vocalglue;

namespace {

constexpr double kRate = 48000.0;

KeyEstimate key_of(int tonic, ScaleMode m, double c = 0.8) { return {tonic, m, c}; }

// A tune that starts and ends on the tonic, leans on the dominant and walks
// the scale: 1 2 3 5 3 2 1 5 4 3 2 1 (degrees of the key), a note a second.
NoteSegmentation tune_in(int tonic, ScaleMode mode, double detune_semitones = 0.0) {
    NoteSegmentation s;
    const int degrees[] = {0, 1, 2, 4, 2, 1, 0, 4, 3, 2, 1, 0, 0, 0};
    std::uint64_t at = 0;
    for (int d : degrees) {
        VocalNote n;
        n.start = at;
        n.end = at + 48000;
        n.midi = 60 + tonic + scale_steps(mode)[static_cast<std::size_t>(d)] + detune_semitones;
        s.notes.push_back(n);
        at = n.end + 4800;
    }
    return s;
}

void test_mix_all_keys() {
    int exact = 0, relative = 0;
    for (int t = 0; t < 12; ++t)
        for (const bool minor : {false, true}) {
            MonoBuffer mix;
            mix.sample_rate = kRate;
            mix.samples = progression(t, minor, kRate);
            vg::KeyVote v;
            std::string err;
            check(vg::vote_from_mix(mix, nullptr, v, err) && v.valid, "mix vote: " + err);
            const KeyEstimate truth = key_of(t, minor ? ScaleMode::Minor : ScaleMode::Major);
            if (v.key.tonic == t && v.key.mode == truth.mode) ++exact;
            else if (vg::same_pitch_set(v.key, truth)) ++relative;
        }
    std::printf("key from the mix: %d/24 exact, %d relative confusions\n", exact, relative);
    check(exact >= 22, "at least 22 of 24 exact keys from the mix, got " + std::to_string(exact));
}

void test_singer_all_keys() {
    int exact = 0, same_set = 0;
    for (int t = 0; t < 12; ++t)
        for (const bool minor : {false, true}) {
            const ScaleMode m = minor ? ScaleMode::Minor : ScaleMode::Major;
            const vg::KeyVote v = vg::vote_from_notes(tune_in(t, m));
            check(v.valid, "singer vote exists");
            if (v.key.tonic == t && v.key.mode == m) ++exact;
            if (vg::same_pitch_set(v.key, key_of(t, m))) ++same_set;
        }
    std::printf("key from the singer: %d/24 exact, %d/24 right pitch set\n", exact, same_set);
    check(same_set == 24, "the singer's key names the right pitch set in all 24, got " + std::to_string(same_set));
    check(exact >= 22, "at least 22 of 24 exact from the singer, got " + std::to_string(exact));
}

void test_tuning() {
    const double d = vg::lead_tuning_semitones(tune_in(0, ScaleMode::Major, 0.3));
    check(std::fabs(d - 0.3) < 0.02, "a singer 30 cents sharp has +0.3 st of tuning, got " + std::to_string(d));
    // A singer 30 cents sharp still gets the right key.
    check(vg::vote_from_notes(tune_in(7, ScaleMode::Major, 0.3)).key.tonic == 7, "a sharp singer keeps his key");
    check(vg::lead_tuning_semitones(NoteSegmentation{}) == 0.0, "no notes, no offset");
}

void test_combine() {
    std::string err;
    KeyEstimate out;
    vg::KeyVote a{key_of(2, ScaleMode::Major, 0.6), true}, b{key_of(2, ScaleMode::Major, 0.5), true};
    check(vg::combine_votes(a, b, out, err) && out.tonic == 2 && std::fabs(out.confidence - 0.8) < 1e-9,
          "the same key from both votes raises the confidence to 1-(1-a)(1-b)");
    // D major and B minor: the mix wins, the confidence still rises.
    vg::KeyVote rel{key_of(11, ScaleMode::Minor, 0.7), true};
    check(vg::combine_votes(a, rel, out, err) && out.tonic == 2 && out.mode == ScaleMode::Major && out.confidence > 0.6,
          "a relative key from the singer agrees with the mix");
    vg::KeyVote other{key_of(7, ScaleMode::Major, 0.55), true};
    check(vg::combine_votes(a, other, out, err) && out.tonic == 2 && out.confidence < kKeyConfirmBelow,
          "two different pitch sets: the stronger wins, below the confirmation line");
    check(vg::combine_votes({}, b, out, err) && out.tonic == 2 && out.confidence == 0.5, "one vote is that vote");
    check(vg::combine_votes(a, {}, out, err) && out.confidence == 0.6, "the other vote alone");
    check(!vg::combine_votes({}, {}, out, err) && !err.empty(), "no vote at all is an error with a reason");
}

void test_silence_and_cancel() {
    MonoBuffer silent;
    silent.sample_rate = kRate;
    silent.samples.assign(static_cast<std::size_t>(5 * kRate), 0.0f);
    vg::KeyVote v;
    std::string err;
    check(vg::vote_from_mix(silent, nullptr, v, err) && !v.valid, "a silent mix has no vote and is not an error");
    MonoBuffer mix;
    mix.sample_rate = kRate;
    mix.samples = progression(0, false, kRate);
    std::atomic<bool> stop{true};
    check(!vg::vote_from_mix(mix, &stop, v, err) && err == "cancelled", "cancel is reported");
}

}  // namespace

int main() {
    test_mix_all_keys();
    test_singer_all_keys();
    test_tuning();
    test_combine();
    test_silence_and_cancel();
    if (failures() == 0) std::puts("vocalglue key: all passed");
    return failures() == 0 ? 0 : 1;
}
