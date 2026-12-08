// SPDX-License-Identifier: GPL-3.0-or-later
//
// PyinNoteSegmenter, on the synthetic singer of pitch_singer.h: the same
// notes as sung through white noise, and octave safety across vowels. The pYIN
// tracker itself is tested against YIN in common/pitch (test_pyin.cpp).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "note_segmenter.h"
#include "vocalglue_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::vgtest;
namespace vg = sonora::analyze::vocalglue;
using pitchsinger::add_noise;
using pitchsinger::melody;

namespace {

constexpr double kRate = 48000.0;

// The segmenter on pYIN: the same notes as the singer sang, the pitch
// track kept, through white noise at 5 dB.
void test_segmenter() {
    const std::vector<SungNote> notes = melody();
    SungLine line = sing(notes, kRate, 2);
    NoteSegmentation clean;
    vg::PyinNoteSegmenter seg;
    std::string err;
    check(seg.segment(line.audio, clean, err), "segment clean: " + err);
    add_noise(line.audio.samples, line, notes.size(), 5.0, false, 11);
    NoteSegmentation out;
    check(seg.segment(line.audio, out, err), "segment: " + err);
    const auto voiced_of = [](const NoteSegmentation& s) {
        std::vector<double> v;
        for (const VocalNote& n : s.notes)
            if (n.voiced) v.push_back(n.midi);
        return v;
    };
    const std::vector<double> v = voiced_of(out), v0 = voiced_of(clean);
    check(v0.size() == notes.size(), "clean: all " + std::to_string(notes.size()) + " notes, got " + std::to_string(v0.size()));
    check(v.size() == notes.size(), "white 5 dB: all notes, got " + std::to_string(v.size()));
    double worst_nominal = 0.0, worst_noise = 0.0;
    for (std::size_t k = 0; k < std::min(v.size(), v0.size()) && k < notes.size(); ++k) {
        // A note of 2.5 vibrato cycles has a median a few cents off its
        // nominal pitch whatever the tracker; noise must not add to it.
        worst_nominal = std::max(worst_nominal, std::fabs(v[k] - notes[k].midi) * 100.0);
        worst_noise = std::max(worst_noise, std::fabs(v[k] - v0[k]) * 100.0);
    }
    std::printf("pYIN segmenter, white 5 dB: %zu notes of %zu; worst note pitch %.1f cents from nominal, %.1f from the clean run\n",
                v.size(), notes.size(), worst_nominal, worst_noise);
    check(worst_nominal <= 20.0, "each note within 20 cents of nominal, worst " + std::to_string(worst_nominal));
    check(worst_noise <= 5.0, "noise moves no note by more than 5 cents, worst " + std::to_string(worst_noise));
    check(out.contour_hop == 240 && out.contour_midi.size() == line.audio.samples.size() / 240 + 1,
          "the pitch track is kept on the 5 ms grid");
    check(segmentation_valid(out, err), "notes sorted and apart: " + err);
    vg::YinNoteSegmenter yin;
    NoteSegmentation yin_out;
    std::size_t yin_voiced = 0;
    if (yin.segment(line.audio, yin_out, err))
        for (const VocalNote& n : yin_out.notes) yin_voiced += n.voiced ? 1 : 0;
    std::printf("YIN segmenter, same audio: %zu voiced notes (28 sung)\n", yin_voiced);
}

// Octave safety across vowels, clean: a narrow /a/ on E4 has a strong second
// harmonic (a short dip 0.18 above the true one) and must not jump up, and the
// five-resonance Klatt vowel, where plain YIN drops octaves, must hold. Every
// note within 10 cents of nominal.
void test_vowels() {
    struct Set {
        const char* name;
        std::vector<SungNote> melody;
    } sets[] = {{"narrow", c_major_melody()},
                {"wide", c_major_melody(vowel_a_wide(), vowel_i_wide())},
                {"Klatt", c_major_melody(vowel_a_klatt(), vowel_i_klatt())}};
    for (const Set& set : sets) {
        const SungLine line = sing(set.melody, kRate, 4);
        vg::PyinNoteSegmenter seg;
        NoteSegmentation out;
        std::string err;
        check(seg.segment(line.audio, out, err), std::string(set.name) + ": " + err);
        std::vector<double> v;
        for (const VocalNote& n : out.notes)
            if (n.voiced) v.push_back(n.midi);
        check(v.size() == set.melody.size(), std::string(set.name) + ": all notes found, got " + std::to_string(v.size()));
        double worst = 0.0;
        for (std::size_t k = 0; k < std::min(v.size(), set.melody.size()); ++k)
            worst = std::max(worst, std::fabs(v[k] - set.melody[k].midi) * 100.0);
        std::printf("pYIN %s vowels: worst note %.1f cents from nominal\n", set.name, worst);
        check(worst <= 10.0, std::string(set.name) + ": every note within 10 cents of nominal, worst " + std::to_string(worst));
    }
}

void test_silence() {
    std::vector<float> silence(48000, 0.0f);
    vg::PyinNoteSegmenter seg;
    NoteSegmentation out;
    std::string why;
    MonoBuffer mb{silence, 48000.0};
    check(!seg.segment(mb, out, why), "silence has no notes");
}

}  // namespace

int main() {
    test_segmenter();
    test_vowels();
    test_silence();
    if (failures()) return 1;
    std::puts("vocalglue pyin: all passed");
    return 0;
}
