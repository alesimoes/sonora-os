// SPDX-License-Identifier: GPL-3.0-or-later
// The roots a guitar plays (ADR-0413 section 3), on plucked strings
// (common/pluck) as a DI hears them: how much of the playing has its right root.
#include <atomic>
#include <cmath>
#include <string>
#include <vector>

#include "sonora/pitch/root_line.h"
#include "sonora/pluck/pluck_string.h"
#include "synth.h"

using namespace sonora::pitch;

namespace {

constexpr uint32_t kRate = 48000;
constexpr double kB1 = 61.735, kC2 = 65.406, kD2 = 73.416, kE2 = 82.407, kF2 = 87.307, kG2 = 97.999, kA2 = 110.0;
constexpr double kLead = 0.3;

struct Riff {
    std::vector<double> roots;
    double step = 0.25;    // seconds a note
    double ring = 3.0;     // T60
    bool chord = false;    // root, fifth and octave
};

std::vector<float> play(const Riff& r) {
    std::vector<float> x = pitchtest::noise(kLead + r.step * double(r.roots.size()) + 0.5, kRate, 0.0001);
    uint64_t seed = 1;
    for (std::size_t i = 0; i < r.roots.size(); ++i) {
        const auto first = std::size_t((kLead + r.step * double(i)) * kRate);
        const auto length = std::size_t(0.95 * r.step * kRate);
        for (const double ratio : r.chord ? std::vector<double>{1.0, 1.49831, 2.0} : std::vector<double>{1.0}) {
            sonora::pluck::PluckString s;
            sonora::pluck::StringSpec spec;
            spec.hz = r.roots[i] * ratio;
            spec.t60_s = r.ring;
            spec.brightness = 0.6;
            spec.gain = ratio == 1.0 ? 0.3 : 0.22;
            if (!s.start(spec, kRate, seed++)) continue;
            for (std::size_t n = 0; n < length; ++n) {
                if (n + 480 == length) s.damp(0.02);
                x[first + n] += float(s.tick());
            }
        }
    }
    return x;
}

std::vector<RootNote> line_of(const std::vector<float>& x) {
    std::vector<RootNote> out;
    std::string why;
    if (!find_root_line(x, kRate, {}, out, why)) std::fprintf(stderr, "refused: %s\n", why.c_str());
    return out;
}

// The share of the playing time whose note is the root played, within 60 cents.
double right_share(const Riff& r, const std::vector<RootNote>& line) {
    int all = 0, right = 0;
    for (std::size_t i = 0; i < r.roots.size(); ++i)
        for (double t = 0.01; t < 0.95 * r.step; t += 0.005) {
            const auto at = int64_t((kLead + r.step * double(i) + t) * kRate);
            ++all;
            for (const RootNote& n : line)
                if (n.start <= at && at < n.end && std::fabs(1200.0 * std::log2(n.hz / r.roots[i])) < 60.0) ++right;
        }
    return double(right) / double(all);
}

int check_riff(const char* name, const Riff& r, double bar) {
    const std::vector<RootNote> line = line_of(play(r));
    const double share = right_share(r, line);
    std::printf("%s: %.0f %% of the time on the right root, %zu notes\n", name, 100.0 * share, line.size());
    CHECK(share >= bar);
    for (std::size_t i = 0; i < line.size(); ++i) {
        CHECK(line[i].start < line[i].end && line[i].confidence >= 0.0 && line[i].confidence <= 1.0);
        CHECK(i == 0 || line[i - 1].end <= line[i].start);   // one line, never two notes at once
    }
    return 0;
}

// Bars under what the numpy model of the same algorithm gave on its own
// synthetic riffs (ADR-0413 section 8): 99 % open, 82 to 92 % on fast ones.
int test_riffs() {
    const std::vector<double> standard{kE2, kG2, kA2, kE2, kF2, 146.832}, drop{kC2, kD2, kF2, kC2, kG2, kC2},
        seven{kB1, kD2, kE2, kB1, kG2, kB1};
    int bad = 0;
    for (const auto& roots : {standard, drop, seven}) {
        bad += check_riff("open notes", {roots, 0.25, 3.0, false}, 0.85);
        bad += check_riff("open power chords", {roots, 0.25, 3.0, true}, 0.85);
        bad += check_riff("muted sixteenths at 120", {roots, 0.125, 0.25, false}, 0.70);
        bad += check_riff("muted power chords at 120", {roots, 0.125, 0.25, true}, 0.65);
    }
    return bad;
}

// The low strings of a drop tuning: not an octave up, whatever a power chord
// shares with the note under it.
int test_drop_tuning_is_not_an_octave_up() {
    for (const bool chord : {false, true}) {
        const std::vector<RootNote> line = line_of(play({{kC2}, 1.5, 3.0, chord}));
        CHECK(line.size() == 1);
        CHECK(std::fabs(1200.0 * std::log2(line[0].hz / kC2)) < 30.0);
        CHECK(std::fabs(double(line[0].start) / kRate - kLead) < 0.03);
    }
    return 0;
}

// What the boost must not do: open and close with every stroke of one root.
int test_repeats_are_one_note() {
    const std::vector<RootNote> line = line_of(play({std::vector<double>(12, kE2), 0.125, 0.15, false}));
    CHECK(line.size() == 1);
    CHECK(line[0].end - line[0].start > int64_t(1.2 * kRate));
    return 0;
}

int test_silence_and_refusals() {
    CHECK(line_of(std::vector<float>(kRate, 0.0f)).empty());
    CHECK(line_of({}).empty());
    CHECK(line_of(pitchtest::noise(1.0, kRate, 0.0001)).empty());   // -80 dBFS of hiss
    std::vector<RootNote> out;
    std::string why;
    CHECK(!find_root_line(std::vector<float>(100, 0.1f), 4000, {}, out, why) && !why.empty());
    const std::atomic<bool> cancel{true};
    RootLineControl control;
    control.cancel = &cancel;
    CHECK(!find_root_line(std::vector<float>(kRate, 0.1f), kRate, {}, out, why, control) && why.empty());
    return 0;
}

}  // namespace

int main() {
    const int bad = test_riffs() + test_drop_tuning_is_not_an_octave_up() + test_repeats_are_one_note() +
                    test_silence_and_refusals();
    return bad == 0 ? 0 : 1;
}
