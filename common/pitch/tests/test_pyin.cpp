// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pYIN tracker against the YIN tracker, on a synthetic singer whose f0 is
// known at every frame: 28 notes of 0.45 s, two thirds of them with a +-35
// cent vibrato at 5.5 Hz, two vowels, sibilant bursts between some, in clean
// audio, white noise and low-pass-heavy ("pink") noise at stated SNRs. Per
// condition, over the frames at least 40 ms inside a note: how many are called
// voiced (recall), how many of those are more than 50 cents from the truth
// (gross), and the median error of the rest. Frames in the gaps count against
// a false voiced rate. The bar: pYIN is never worse than YIN beyond 0.5 %, is
// better where YIN breaks, and holds recall >= 97 % and gross <= 5 % down to
// 5 dB (white) and 8 dB (pink). The note segmenter built on it is tested in
// plugins/analyze (test_vocalglue_pyin.cpp).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "pitch_singer.h"
#include "sonora/pitch/pyin_tracker.h"

using namespace pitchsinger;

namespace {

constexpr double kRate = 48000.0;

struct Audio {
    std::vector<float> samples;
    double sample_rate = kRate;
};
using SungLine = SungLineOf<Audio>;

int g_failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++g_failures;
    }
}

SungLine sing(const std::vector<SungNote>& notes, std::uint64_t seed) {
    return sing_into<Audio>(notes, kRate, seed, 0.14);
}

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
        SungLine line = sing(notes, 1);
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
    // Deterministic.
    const std::vector<SungNote> notes = melody();
    SungLine line = sing(notes, 5);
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
    test_robustness();
    if (g_failures) return 1;
    std::puts("pitch pyin: all passed");
    return 0;
}
