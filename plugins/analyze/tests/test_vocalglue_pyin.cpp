// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pYIN tracker and PyinNoteSegmenter (pyin_track.h) against the YIN tracker
// of common/pitch, on a synthetic singer whose f0 is known at every frame: 28
// notes of 0.45 s, two thirds of them with a +-35 cent vibrato at 5.5 Hz, two
// vowels, sibilant bursts between some, in clean audio, white noise and
// low-pass-heavy ("pink") noise at stated SNRs. Per condition, over the
// frames at least 40 ms inside a note: how many are called voiced (recall),
// how many of those are more than 50 cents from the truth (gross), and the
// median error of the rest. Frames in the gaps count against a false voiced
// rate. The bar: pYIN is never worse than YIN beyond 0.5 %, is better where
// YIN breaks, and holds recall >= 97 % and gross <= 5 % down to 5 dB (white)
// and 8 dB (pink).
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "note_segmenter.h"
#include "sonora/pitch/pyin_tracker.h"
#include "vocalglue_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::vgtest;
namespace vg = sonora::analyze::vocalglue;

namespace {

constexpr double kRate = 48000.0;

struct Score {
    double recall = 0.0, false_voiced = 0.0, gross = 0.0, median_cents = 0.0;
};

Score score(const sonora::pitch::Contour& c, const SungLine& line, const std::vector<SungNote>& notes) {
    const double guard = 0.04 * kRate;
    std::size_t truth = 0, hit = 0, gap = 0, false_voiced = 0, gross = 0;
    std::vector<double> errs;
    for (std::size_t i = 0; i < c.frames.size(); ++i) {
        const double pos = double(i * c.hop);
        int inside = -1;
        bool edge = false;
        for (std::size_t k = 0; k < notes.size(); ++k) {
            if (pos < double(line.starts[k]) - guard || pos >= double(line.ends[k]) + guard) continue;
            if (pos >= double(line.starts[k]) + guard && pos < double(line.ends[k]) - guard) inside = int(k);
            else edge = true;
        }
        if (edge) continue;
        if (inside < 0) {
            ++gap;
            false_voiced += c.frames[i].voiced ? 1 : 0;
            continue;
        }
        ++truth;
        if (!c.frames[i].voiced) continue;
        ++hit;
        const SungNote& n = notes[std::size_t(inside)];
        const double t = (pos - double(line.starts[std::size_t(inside)])) / kRate;
        const double want = (n.midi - 69.0) * 100.0 + n.vibrato_cents * std::sin(2.0 * kPi * 5.5 * t);
        const double e = std::fabs(double(c.frames[i].cents) - want);
        if (e > 50.0) ++gross;
        else errs.push_back(e);
    }
    std::sort(errs.begin(), errs.end());
    Score s;
    s.recall = double(hit) / double(std::max<std::size_t>(1, truth));
    s.false_voiced = double(false_voiced) / double(std::max<std::size_t>(1, gap));
    s.gross = double(gross) / double(std::max<std::size_t>(1, hit));
    s.median_cents = errs.empty() ? 0.0 : errs[errs.size() / 2];
    return s;
}

std::vector<SungNote> melody() {
    const double m[] = {55, 57, 59, 60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 72, 67, 64, 60, 55, 79, 81, 81, 62, 48, 52, 50, 67, 71, 74};
    std::vector<SungNote> v;
    for (std::size_t i = 0; i < sizeof(m) / sizeof(m[0]); ++i) {
        SungNote n;
        n.midi = m[i];
        n.seconds = 0.45;
        n.vibrato_cents = (i % 3 == 0) ? 0.0 : 35.0;
        n.vowel = (i % 2) ? vowel_i() : vowel_a_wide();
        n.sibilant_after = (i % 2) != 0;
        v.push_back(n);
    }
    return v;
}

// White noise, or a low-pass-heavy mixture (about -6 dB/octave below 1 kHz,
// the worst case for a period detector: low lags correlate), at `snr_db`
// against the sung part's RMS.
void add_noise(std::vector<float>& x, const SungLine& line, std::size_t notes, double snr_db, bool pink, std::uint64_t seed) {
    double e = 0.0;
    std::size_t n = 0;
    for (std::size_t k = 0; k < notes; ++k)
        for (std::size_t i = line.starts[k]; i < line.ends[k]; ++i) e += double(x[i]) * double(x[i]), ++n;
    const double amp = std::sqrt(e / double(n)) * std::pow(10.0, -snr_db / 20.0) * std::sqrt(3.0);
    vocalglue::Rng rng(seed);
    double lp = 0.0, lp2 = 0.0;
    for (float& v : x) {
        const double w = rng.uniform() * amp;
        if (!pink) {
            v += float(w);
        } else {
            lp = 0.95 * lp + 0.05 * w;
            lp2 = 0.8 * lp2 + 0.2 * w;
            v += float(0.5 * w + 1.5 * lp2 + 3.0 * lp);
        }
    }
}

struct Condition {
    const char* name;
    double snr_db;
    bool pink;
    bool pyin_must_hold;  // the absolute bar applies
};

void test_contour_accuracy() {
    const std::vector<SungNote> notes = melody();
    const Condition conditions[] = {{"clean", 99.0, false, true}, {"white 12 dB", 12.0, false, true},
                                    {"white 5 dB", 5.0, false, true}, {"white 2 dB", 2.0, false, false},
                                    {"pink 12 dB", 12.0, true, true}, {"pink 8 dB", 8.0, true, true}};
    for (const Condition& cd : conditions) {
        SungLine line = sing(notes, kRate, 1);
        std::vector<float> x = line.audio.samples;
        if (cd.snr_db < 90.0) add_noise(x, line, notes.size(), cd.snr_db, cd.pink, 7);
        sonora::pitch::YinTracker yin;
        sonora::pitch::PyinTracker pyin;
        sonora::pitch::Contour cy, cp;
        std::string why;
        check(yin.track(x, 48000, cy, why), "yin: " + why);
        check(pyin.track(x, 48000, cp, why), "pyin: " + why);
        const Score a = score(cy, line, notes), b = score(cp, line, notes);
        std::printf("%-12s YIN : recall %.3f gross %.3f false-voiced %.3f median %.2f cents\n", cd.name, a.recall, a.gross,
                    a.false_voiced, a.median_cents);
        std::printf("%-12s pYIN: recall %.3f gross %.3f false-voiced %.3f median %.2f cents\n", cd.name, b.recall, b.gross,
                    b.false_voiced, b.median_cents);
        check(cp.frames.size() == cy.frames.size() && cp.hop == cy.hop, std::string(cd.name) + ": same frame grid as YIN");
        check(b.recall >= a.recall - 0.005, std::string(cd.name) + ": pYIN recall is not below YIN's");
        check(b.gross <= a.gross + 0.005, std::string(cd.name) + ": pYIN gross errors are not above YIN's");
        check(b.false_voiced <= a.false_voiced + 0.005, std::string(cd.name) + ": pYIN does not call more gap frames voiced");
        if (cd.pyin_must_hold) {
            check(b.recall >= 0.97, std::string(cd.name) + ": pYIN recall >= 97 %");
            check(b.gross <= 0.05, std::string(cd.name) + ": pYIN gross errors <= 5 %");
            check(b.median_cents <= 3.0, std::string(cd.name) + ": pYIN median error <= 3 cents");
        }
        // Where YIN breaks (white 2 dB, pink 8 dB) pYIN must be clearly ahead.
        if (std::string(cd.name) == "white 2 dB" || std::string(cd.name) == "pink 8 dB")
            check(b.recall - a.recall >= 0.3 || a.gross - b.gross >= 0.3,
                  std::string(cd.name) + ": pYIN is clearly better than YIN where YIN breaks");
    }
}

// The segmenter built on it: the same notes as the singer sang, the pitch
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

void test_robustness() {
    sonora::pitch::PyinTracker t;
    sonora::pitch::Contour c;
    std::string why;
    std::vector<float> bad(48000, 0.1f);
    bad[100] = std::nanf("");
    check(!t.track(bad, 48000, c, why), "a non-finite sample is refused");
    check(!t.track(std::vector<float>(100, 0.0f), 4000, c, why), "a rate under 8 kHz is refused");
    sonora::pitch::PyinConfig cfg;
    cfg.bin_cents = 1.0;
    sonora::pitch::PyinTracker t2(cfg);
    check(!t2.track(std::vector<float>(1000, 0.0f), 48000, c, why), "an out-of-range configuration is refused");
    std::vector<float> silence(48000, 0.0f);
    check(t.track(silence, 48000, c, why), "silence is tracked");
    check(c.voiced_count() == 0, "silence has no voiced frame");
    vg::PyinNoteSegmenter seg;
    NoteSegmentation out;
    MonoBuffer mb{silence, 48000.0};
    check(!seg.segment(mb, out, why), "silence has no notes");
    // Deterministic.
    const std::vector<SungNote> notes = melody();
    SungLine line = sing(notes, kRate, 5);
    sonora::pitch::Contour c1, c2;
    check(t.track(line.audio.samples, 48000, c1, why) && t.track(line.audio.samples, 48000, c2, why), "track twice");
    bool same = c1.frames.size() == c2.frames.size();
    for (std::size_t i = 0; same && i < c1.frames.size(); ++i)
        same = c1.frames[i].voiced == c2.frames[i].voiced && c1.frames[i].cents == c2.frames[i].cents;
    check(same, "the same audio gives the same track");
}

}  // namespace

int main() {
    test_contour_accuracy();
    test_segmenter();
    test_vowels();
    test_robustness();
    if (failures()) return 1;
    std::puts("vocalglue pyin: all passed");
    return 0;
}
