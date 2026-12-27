// SPDX-License-Identifier: GPL-3.0-or-later
// Moving and stretching sung notes (ADR-0398 section 3) on a source-filter
// voice: the note lands where it was put, its pitch, level and formants stay,
// no click is made, and what was not moved is the input, sample for sample.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "sonora/pitch/time_warp.h"
#include "synth.h"
#include "voice_synth.h"

using namespace sonora;
using namespace sonora::pitch;

namespace {

constexpr uint32_t kRate = 48000;

struct Edge {
    int32_t start, end;
};

// Two notes, 0.5-1.5 s and 1.7-2.5 s; the first one's edges are moved, the
// second held. Room noise 50 dB under the voice.
struct Case {
    std::vector<float> in, out;
};

bool move_first(double hz, Edge move, Case& c) {
    const auto first = voicesynth::note_level(0.5, 1.5, 0.03);
    const auto second = voicesynth::note_level(1.7, 2.5, 0.03);
    c.in = voicesynth::sing(3.0, kRate, [hz](double) { return hz; },
                            [&](double t) { return first(t) + second(t); }, voicesynth::vowel_a())
               .samples;
    const std::vector<float> room = pitchtest::noise(3.0, kRate, 0.0015);
    for (std::size_t i = 0; i < c.in.size(); ++i) c.in[i] += room[i];
    api::TuneNote a, b;
    a.start = 24000, a.end = 72000, a.move_start = move.start, a.move_end = move.end;
    b.start = 81600, b.end = 120000;
    TimeMap map;
    std::string why;
    Planar out;
    if (!time_map({{a, b}}, kRate, c.in.size(), 0, c.in.size(), map, why) ||
        !warp_time({c.in}, kRate, map, out, why)) {
        std::fprintf(stderr, "refused: %s\n", why.c_str());
        return false;
    }
    c.out = out[0];
    return true;
}

double onset(const std::vector<float>& x) {
    std::size_t i = 0;
    while (i < x.size() && std::fabs(x[i]) < 0.05f) ++i;
    return double(i) / kRate;
}

int test_moved_and_stretched() {
    for (const double hz : {98.0, 150.0, 220.0, 440.0, 700.0}) {
        for (const Edge e : {Edge{4800, 4800}, Edge{-4800, 4800}, Edge{0, -9600}, Edge{7000, -2400}}) {
            Case c;
            CHECK(move_first(hz, e, c));
            CHECK(c.out.size() == c.in.size());
            // Where it was put, to within the cycle a splice must respect.
            const double late = onset(c.out) - onset(c.in) - double(e.start) / kRate;
            CHECK(std::fabs(late) < 0.006);
            // The note held after it is untouched from its consonant on.
            CHECK(std::equal(c.in.begin() + 80000, c.in.end(), c.out.begin() + 80000));
            if (e.start == 0) CHECK(std::equal(c.in.begin(), c.in.begin() + 23000, c.out.begin()));

            const double from = 0.5 + double(e.start) / kRate + 0.08;
            const double to = 1.5 + double(e.end) / kRate - 0.08;
            const double middle = 0.5 * (from + to), width = 0.6 * (to - from);
            const double sung = voicesynth::steady_hz(c.out, kRate, hz, middle, width);
            CHECK(std::fabs(1200.0 * std::log2(sung / hz)) < 4.0);
            const std::vector<double> in_db = voicesynth::level_db(c.in, kRate, 0.6, 1.4);
            const std::vector<double> out_db = voicesynth::level_db(c.out, kRate, from, to);
            const auto was = std::minmax_element(in_db.begin(), in_db.end());
            const auto is = std::minmax_element(out_db.begin(), out_db.end());
            CHECK(*is.first > *was.first - 1.0 && *is.second < *was.second + 1.0);
            CHECK(voicesynth::sharpest(c.out, kRate, 0.0, 3.0) <
                  1.2 * voicesynth::sharpest(c.in, kRate, 0.0, 3.0));
        }
    }
    return 0;
}

// Breath and consonants have no cycle to splice at: the level must not flutter.
int test_noise_keeps_its_level() {
    const std::vector<float> in = pitchtest::noise(2.0, kRate, 0.3);
    TimeMap map({{0, 0}, {24000, 24000}, {48000, 72000}, {96000, 96000}});
    Planar out;
    std::string why;
    CHECK(warp_time({in}, kRate, map, out, why));
    const auto mean = [](const std::vector<double>& v) {
        double sum = 0.0;
        for (const double x : v) sum += x;
        return sum / double(v.size());
    };
    const double was = mean(voicesynth::level_db(in, kRate, 0.6, 1.4));
    const double is = mean(voicesynth::level_db(out[0], kRate, 0.6, 1.4));
    CHECK(std::fabs(is - was) < 0.5);
    return 0;
}

int test_channels_and_refusals() {
    const std::vector<float> left = pitchtest::tone(1.0, kRate, [](double) { return -900.0; });
    std::vector<float> right = left;
    for (float& v : right) v *= 0.5f;
    TimeMap map({{0, 0}, {24000, 28800}, {48000, 48000}});
    Planar out;
    std::string why;
    CHECK(warp_time({left, right}, kRate, map, out, why) && out.size() == 2);
    // Cut at the same places: the image does not move.
    for (std::size_t i = 0; i < out[0].size(); ++i) CHECK(std::fabs(out[1][i] - 0.5f * out[0][i]) < 1e-6f);

    Planar same;
    CHECK(warp_time({left}, kRate, TimeMap(), same, why) && same[0] == left);
    Planar untouched;
    CHECK(!warp_time({}, kRate, map, untouched, why) && !why.empty());
    CHECK(!warp_time({left, {0.0f}}, kRate, map, untouched, why));
    CHECK(!warp_time({left}, kRate, TimeMap({{0, 0}, {48000, 24000}, {40000, 48000}}), untouched, why));
    CHECK(untouched.empty());
    return 0;
}

}  // namespace

int main() {
    if (int r = test_moved_and_stretched()) return r;
    if (int r = test_noise_keeps_its_level()) return r;
    if (int r = test_channels_and_refusals()) return r;
    std::printf("pitch_time_warp: ok\n");
    return 0;
}
