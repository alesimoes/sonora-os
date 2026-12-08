// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the ui/pitch tests share: a CHECK that names the line, an analysis made
// by hand (as analyse_voice would leave it), a stand-in for target_contour and
// a region to hold them. The editor is tested against the contract, not the
// analysis behind it.
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/ui_pitch/pitch_editor_model.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

namespace pitchtest {

constexpr uint32_t kRate = 48000;
constexpr std::size_t kHop = 240;  // 5 ms

struct Sung {
    std::size_t start, end;
    double cents;  // from A4
};

// Flat notes, voiced inside them and unvoiced between, in C major.
inline sonora::pitch::VoiceAnalysis analysis(const std::vector<Sung>& sung, std::size_t length,
                                             double confidence = 0.9) {
    sonora::pitch::VoiceAnalysis a;
    a.contour.rate = kRate;
    a.contour.hop = kHop;
    a.contour.length = length;
    a.contour.frames.resize(length / kHop + 1);
    a.centre_cents.assign(a.contour.frames.size(), 0.0f);
    for (const Sung& s : sung) {
        sonora::pitch::VoiceNote n;
        n.start = s.start;
        n.end = s.end;
        n.median_cents = s.cents;
        n.attack_end = s.start;
        n.release_start = s.end;
        a.notes.push_back(n);
        for (std::size_t i = (s.start + kHop - 1) / kHop; i * kHop < s.end; ++i) {
            a.contour.frames[i].voiced = true;
            a.contour.frames[i].cents = float(s.cents);
            a.centre_cents[i] = float(s.cents);
        }
    }
    a.key.tonic = 0;
    a.key.confidence = confidence;
    return a;
}

// Three notes over 3 s: A3 30 cents sharp, C4 35 flat, E4 in tune.
inline sonora::pitch::VoiceAnalysis three_notes() {
    return analysis({{24000, 48000, -1170.0}, {48000, 72000, -935.0}, {96000, 120000, -500.0}},
                    144000);
}

inline sonora::ui_pitch::PitchRegion region() {
    sonora::ui_pitch::PitchRegion r;
    r.id = 7;
    r.position = 48000;
    r.length = 144000;
    r.rate = kRate;
    r.name = "Lead 1";
    return r;
}

// Stands in for target_contour(): each edited span flat on its target.
inline bool flat_target(const sonora::pitch::VoiceAnalysis& a, const sonora::api::TuneSpec& edits,
                        sonora::pitch::TargetContour& out, std::string&) {
    out = sonora::pitch::TargetContour{};
    out.rate = a.contour.rate;
    out.hop = a.contour.hop;
    for (const sonora::pitch::PitchFrame& f : a.contour.frames) {
        out.source_cents.push_back(f.cents);
        out.target_cents.push_back(f.cents);
        out.voiced.push_back(f.voiced ? 1 : 0);
    }
    for (const sonora::api::TuneNote& n : edits.notes) {
        for (std::size_t i = std::size_t(n.start) / kHop;
             i < out.target_cents.size() && i * kHop < n.end; ++i) {
            out.target_cents[i] = float(n.target_cents);
        }
    }
    return true;
}

// A model on the three notes, ready to edit.
inline bool open_three(sonora::ui_pitch::PitchEditorModel& m) {
    std::string why;
    m.set_target_fn(flat_target);
    return m.open(region(), three_notes(), {}, why);
}

}  // namespace pitchtest
