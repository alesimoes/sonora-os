// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0360 section 2.4: the key of a sung line, and when to stay chromatic.
#include <cmath>
#include <utility>

#include "note_fixtures.h"

using namespace sonora::pitch;
using namespace pitchtest;

namespace {

using Tune = std::vector<std::pair<int, double>>;  // MIDI note, beats

std::vector<VoiceNote> line(const Tune& tune, int transpose = 0, double detune_cents = 0.0) {
    std::vector<VoiceNote> out;
    std::size_t at = 0;
    for (const auto& [midi, beats] : tune) {
        VoiceNote n;
        n.start = at;
        at += std::size_t(beats * 8000);
        n.end = at;
        n.median_cents = 100.0 * (midi + transpose - 69) + detune_cents;
        out.push_back(n);
    }
    return out;
}

const Tune kMajorTune = {{60, 2}, {62, 1}, {64, 2}, {65, 1}, {67, 2}, {69, 1},
                         {67, 1}, {65, 1}, {64, 1}, {62, 1}, {71, 0.5}, {60, 3}};
const Tune kMinorTune = {{57, 3}, {59, 1}, {60, 2}, {62, 1}, {64, 2}, {65, 1},
                         {64, 1}, {62, 1}, {60, 1}, {59, 1}, {55, 0.5}, {57, 3}};

int test_keys() {
    std::fprintf(stderr, "confidence: major %.2f, minor %.2f\n",
                 estimate_key(line(kMajorTune)).confidence, estimate_key(line(kMinorTune)).confidence);
    for (int shift = 0; shift < 12; ++shift) {
        for (const double detune : {0.0, -40.0}) {
            const KeyEstimate major = estimate_key(line(kMajorTune, shift, detune));
            CHECK(major.tonic == shift && !major.minor);
            CHECK(major.confidence >= kKeyConfidenceMin && major.confidence <= 1.0);
            const KeyEstimate minor = estimate_key(line(kMinorTune, shift, detune));
            CHECK(minor.tonic == (9 + shift) % 12 && minor.minor);
            CHECK(minor.confidence >= kKeyConfidenceMin);
            CHECK(!major.from_session && !minor.from_session);
        }
    }
    return 0;
}

int test_unsure() {
    CHECK(estimate_key({}).confidence == 0.0);
    const double one = estimate_key(line({{60, 4}})).confidence;
    const double three = estimate_key(line({{60, 2}, {64, 2}, {67, 2}})).confidence;
    Tune all;
    for (int m = 60; m < 72; ++m) all.push_back({m, 1.0});
    const double chromatic = estimate_key(line(all)).confidence;
    std::fprintf(stderr, "confidence: one note %.2f, triad %.2f, chromatic %.2f\n", one, three, chromatic);
    CHECK(one < kKeyConfidenceMin);
    CHECK(three < kKeyConfidenceMin);
    CHECK(chromatic < kKeyConfidenceMin);
    return 0;
}

int test_session_key() {
    const Take t = take(1.0, [](double) { return 0.0; });
    AnalysisConfig config;
    config.has_session_key = true;
    config.session_key.tonic = 3;
    config.session_key.minor = true;
    VoiceAnalysis a;
    std::string why;
    CHECK(detail::analyse_contour(t.mono, t.contour, config, a, why));
    CHECK(a.key.tonic == 3 && a.key.minor && a.key.from_session && a.key.confidence == 1.0);
    return 0;
}

}  // namespace

int main() {
    if (int r = test_keys()) return r;
    if (int r = test_unsure()) return r;
    if (int r = test_session_key()) return r;
    std::puts("pitch_key ok");
    return 0;
}
