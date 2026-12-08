// SPDX-License-Identifier: GPL-3.0-or-later
//
// Contours with a known pitch at every frame, for the note and target tests:
// the tracker has its own tests, and here its errors would only blur the bars.
#pragma once

#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "../src/note_internal.h"
#include "synth.h"

namespace pitchtest {

constexpr uint32_t kFixtureRate = 16000;
constexpr std::size_t kFixtureHop = 80;  // 5 ms

struct Take {
    std::vector<float> mono;
    sonora::pitch::Contour contour;
};

// `cents(t)` at every frame where `voiced(t)`; the audio is a flat level
// scaled by `level(t)`, which is all the energy onsets read.
inline Take take(double seconds, const std::function<double(double)>& cents,
                 const std::function<bool(double)>& voiced = {},
                 const std::function<double(double)>& level = {}) {
    Take t;
    t.mono.resize(std::size_t(seconds * kFixtureRate));
    for (std::size_t i = 0; i < t.mono.size(); ++i) {
        const double s = double(i) / kFixtureRate;
        const double a = level ? level(s) : 0.3;
        t.mono[i] = float((!voiced || voiced(s)) ? (i % 2 ? a : -a) : 0.0);
    }
    t.contour.rate = kFixtureRate;
    t.contour.hop = kFixtureHop;
    t.contour.length = t.mono.size();
    t.contour.frames.resize(t.mono.size() / kFixtureHop + 1);
    for (std::size_t i = 0; i < t.contour.frames.size(); ++i) {
        const double s = double(i * kFixtureHop) / kFixtureRate;
        sonora::pitch::PitchFrame& f = t.contour.frames[i];
        f.voiced = s < seconds && (!voiced || voiced(s));
        f.cents = f.voiced ? float(cents(s)) : 0.0f;
    }
    return t;
}

inline bool analyse(const Take& t, sonora::pitch::VoiceAnalysis& out, std::string& why) {
    return sonora::pitch::detail::analyse_contour(t.mono, t.contour, {}, out, why);
}

inline double vib(double t, double hz, double depth, double phase = 0.0) {
    return depth * std::sin(2.0 * kPi * hz * t + phase);
}

}  // namespace pitchtest
