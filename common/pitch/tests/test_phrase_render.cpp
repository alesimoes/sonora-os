// SPDX-License-Identifier: GPL-3.0-or-later
// The audition (ADR-0398 section 5): a phrase in tune and in its new place,
// and the take itself, sample for sample, where nothing is edited.
#include <cmath>
#include <string>
#include <vector>

#include "sonora/pitch/phrase_render.h"
#include "synth.h"
#include "voice_synth.h"

using namespace sonora;
using namespace sonora::pitch;

namespace {

constexpr uint32_t kRate = 48000;

struct Sung {
    std::vector<float> mono;
    VoiceAnalysis analysis;
};

// One A3 note 40 cents sharp, 0.5 to 2 s.
bool sing(Sung& s, std::string& why) {
    const double hz = 220.0 * std::exp2(40.0 / 1200.0);
    s.mono = voicesynth::sing(2.5, kRate, [hz](double) { return hz; },
                              voicesynth::note_level(0.5, 2.0, 0.03), voicesynth::vowel_a())
                 .samples;
    return analyse_voice(s.mono, kRate, AnalysisConfig{}, s.analysis, why);
}

int test_a_phrase_is_tuned_and_moved() {
    Sung s;
    std::string why;
    CHECK(sing(s, why) && s.analysis.notes.size() == 1);
    api::TuneSpec spec;
    api::TuneNote n;
    n.start = s.analysis.notes[0].start;
    n.end = s.analysis.notes[0].end;
    n.target_cents = -1200;
    n.move_start = n.move_end = 4800;
    spec.notes.push_back(n);
    TargetContour target;
    TimeMap map;
    CHECK(target_contour(s.analysis, spec, target, why));
    CHECK(time_map(spec, kRate, s.mono.size(), 0, s.mono.size(), map, why));
    PsolaContourShifter shifter;
    std::vector<float> phrase;
    const uint64_t from = 48000, to = 84000;
    CHECK(render_phrase(s.mono, s.analysis, &target, map, from, to, shifter, phrase, why));
    CHECK(phrase.size() == to - from && phrase.front() == 0.0f);
    const double hz = voicesynth::steady_hz(phrase, kRate, 220.0, 0.375, 0.4);
    CHECK(std::fabs(1200.0 * std::log2(hz / 220.0)) < 8.0);
    // The voice starts 100 ms later than it was sung.
    CHECK(render_phrase(s.mono, s.analysis, &target, map, 0, 48000, shifter, phrase, why));
    std::size_t first = 0;
    while (first < phrase.size() && std::fabs(phrase[first]) < 0.05f) ++first;
    CHECK(double(first) / kRate > 0.59 && double(first) / kRate < 0.64);
    return 0;
}

int test_unedited_is_the_take() {
    Sung s;
    std::string why;
    CHECK(sing(s, why));
    PsolaContourShifter shifter;
    std::vector<float> phrase;
    CHECK(render_phrase(s.mono, s.analysis, nullptr, TimeMap(), 30000, 60000, shifter, phrase, why));
    for (std::size_t i = 300; i + 300 < phrase.size(); ++i) CHECK(phrase[i] == s.mono[30000 + i]);
    CHECK(!render_phrase(s.mono, s.analysis, nullptr, TimeMap(), 60000, 60000, shifter, phrase, why));
    CHECK(!render_phrase(s.mono, s.analysis, nullptr, TimeMap(), 0, s.mono.size() + 1, shifter,
                         phrase, why));
    return 0;
}

}  // namespace

int main() {
    if (int r = test_a_phrase_is_tuned_and_moved()) return r;
    if (int r = test_unedited_is_the_take()) return r;
    std::printf("pitch_phrase_render: ok\n");
    return 0;
}
