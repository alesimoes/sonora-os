// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pitch marks (ADR-0360 section 2.2) on voices whose every glottal closure is
// known: one mark a cycle, each step within 2 % of the true period through a
// vibrato and a glide, the mark at the same place in every cycle (the render
// overlaps neighbouring grains, so a mark that wanders in the cycle is a
// phase error), unvoiced stretches marked at the fixed step, and the refusals.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "pitch_singer.h"
#include "sonora/pitch/marks.h"
#include "sonora/pitch/pyin_tracker.h"
#include "synth.h"
#include "voice_synth.h"

using namespace sonora::pitch;

namespace {

constexpr uint32_t kRate = 48000;

struct StepScore {
    std::size_t steps = 0;
    double worst = 0.0;      // largest |step / true period - 1|
    double wander = 0.0;     // largest change of the mark's place in the cycle between neighbours, in periods
    double spread_ms = 0.0;  // largest departure of the mark's delay after its closure from the median delay
};

// Voiced marks between `from` and `to` seconds against the true f0 and the
// true closures.
StepScore score(const PitchMarks& m, const voicesynth::Voice& v, const std::function<double(double)>& f0,
                double from, double to) {
    StepScore s;
    std::vector<double> place, periods;
    for (std::size_t k = 0; k + 1 < m.size(); ++k) {
        const double a = double(m.positions[k]), b = double(m.positions[k + 1]);
        if (!m.voiced[k] || !m.voiced[k + 1] || a < from * kRate || b > to * kRate) continue;
        const double period = kRate / f0(0.5 * (a + b) / kRate);
        s.worst = std::max(s.worst, std::fabs((b - a) / period - 1.0));
        ++s.steps;
        const auto next = std::lower_bound(v.closures.begin(), v.closures.end(), a);
        if (next == v.closures.begin()) continue;
        place.push_back((a - *(next - 1)) / period);
        periods.push_back(period);
    }
    // The place is a phase: unwrap it along the run before comparing.
    for (std::size_t i = 1; i < place.size(); ++i) {
        place[i] -= std::floor(place[i] - place[i - 1] + 0.5);
        s.wander = std::max(s.wander, std::fabs(place[i] - place[i - 1]));
    }
    // The energy maximum follows the closure by a time the vocal tract sets,
    // not by a share of the period: compare delays, not phases.
    std::vector<double> delay(place.size());
    for (std::size_t i = 0; i < place.size(); ++i) delay[i] = 1000.0 * place[i] * periods[i] / kRate;
    std::vector<double> sorted = delay;
    std::sort(sorted.begin(), sorted.end());
    for (const double d : delay) s.spread_ms = std::max(s.spread_ms, std::fabs(d - sorted[sorted.size() / 2]));
    return s;
}

int test_vibrato_and_glide() {
    // 1.5 s at 220 Hz with a 6 Hz +-40 cent vibrato, then a glide up a fifth
    // over a second: one voiced run.
    const auto f0 = [](double t) {
        const double vib = 40.0 * std::sin(2.0 * voicesynth::kPi * 6.0 * t);
        const double glide = t < 1.5 ? 0.0 : 700.0 * std::min(1.0, t - 1.5);
        return 220.0 * std::exp2((vib + glide) / 1200.0);
    };
    const auto level = voicesynth::note_level(0.1, 2.9);
    const voicesynth::Voice v = voicesynth::sing(3.0, kRate, f0, level, voicesynth::vowel_a());
    PitchMarks m;
    std::string why;
    CHECK(find_pitch_marks(v.samples, voicesynth::true_contour(v.samples.size(), kRate, f0, level), {}, m, why));
    CHECK(validate_pitch_marks(m, why));
    CHECK(m.rate == kRate && m.length == v.samples.size());
    const StepScore s = score(m, v, f0, 0.13, 2.87);
    std::printf("marks vibrato+glide: %zu steps, worst %.2f %%, wander %.3f periods, delay spread %.3f ms\n", s.steps,
                100.0 * s.worst, s.wander, s.spread_ms);
    std::size_t closures = 0;
    for (const double c : v.closures) closures += c >= 0.13 * kRate && c <= 2.87 * kRate;
    CHECK(s.steps + 3 >= closures && s.steps <= closures + 1);
    CHECK(s.worst < 0.02);
    CHECK(s.wander < 0.02);
    CHECK(s.spread_ms < 0.5);
    return 0;
}

int test_tracked_contour_and_gap() {
    // Two notes a fourth apart with a hiss between them, tracked by pYIN.
    const auto f0 = [](double t) { return t < 1.0 ? 196.0 : 261.63; };
    const auto a = voicesynth::note_level(0.1, 0.8), b = voicesynth::note_level(1.2, 1.9);
    const auto level = [&](double t) { return a(t) + b(t); };
    voicesynth::Voice v = voicesynth::sing(2.0, kRate, f0, level, voicesynth::vowel_a());
    const std::vector<float> hiss = pitchtest::noise(0.2, kRate, 0.02);
    for (std::size_t i = 0; i < hiss.size(); ++i) v.samples[std::size_t(0.9 * kRate) + i] += hiss[i];

    Contour contour;
    std::string why;
    CHECK(PyinTracker().track(v.samples, kRate, contour, why));
    PitchMarks m;
    CHECK(find_pitch_marks(v.samples, contour, {}, m, why));
    CHECK(validate_pitch_marks(m, why));
    CHECK(m.positions.front() == 0 && !m.voiced.front());

    const StepScore first = score(m, v, f0, 0.15, 0.75), second = score(m, v, f0, 1.25, 1.85);
    std::printf("marks tracked: %zu + %zu steps, worst %.2f %% / %.2f %%, wander %.3f / %.3f\n", first.steps,
                second.steps, 100.0 * first.worst, 100.0 * second.worst, first.wander, second.wander);
    CHECK(first.steps > 110 && second.steps > 150);
    CHECK(first.worst < 0.02 && second.worst < 0.02);
    CHECK(first.wander < 0.02 && second.wander < 0.02);

    // Unvoiced: about 5 ms apart, and no hole anywhere longer than 7.5 ms.
    std::size_t unvoiced_in_gap = 0;
    for (std::size_t k = 0; k + 1 < m.size(); ++k) {
        const double step_ms = 1000.0 * double(m.positions[k + 1] - m.positions[k]) / kRate;
        CHECK(step_ms <= 7.6);
        if (!m.voiced[k] && !m.voiced[k + 1]) CHECK(step_ms >= 2.4);
        unvoiced_in_gap += !m.voiced[k] && m.positions[k] > 0.9 * kRate && m.positions[k] < 1.1 * kRate;
    }
    CHECK(unvoiced_in_gap >= 30 && unvoiced_in_gap <= 50);
    CHECK(double(m.length - m.positions.back()) <= 0.0076 * kRate);
    return 0;
}

int test_weak_fundamental_and_high_note() {
    // pitch_singer's vowels: scattered harmonic phases, and at 110 Hz a
    // fundamental 25 dB under the first formant's harmonics.
    struct Audio {
        std::vector<float> samples;
        double sample_rate = kRate;
    };
    for (const double midi : {45.0, 57.0, 81.0}) {
        pitchsinger::SungNote note;
        note.midi = midi;
        note.seconds = 0.8;
        note.vibrato_cents = 35.0;
        note.vowel = midi > 70.0 ? pitchsinger::vowel_i() : pitchsinger::vowel_a();
        note.sibilant_after = false;
        const auto line = pitchsinger::sing_into<Audio>({note}, kRate, 7, 0.1);
        const std::vector<float>& x = line.audio.samples;
        const double start = double(line.starts[0]) / kRate, end = double(line.ends[0]) / kRate;
        const auto f0 = [&](double t) {
            const double vib = 35.0 * std::sin(2.0 * pitchsinger::kPi * 5.5 * (t - start));
            return pitchsinger::midi_hz(midi) * std::exp2(vib / 1200.0);
        };
        const auto level = [&](double t) { return t > start && t < end ? 1.0 : 0.0; };
        PitchMarks m;
        std::string why;
        CHECK(find_pitch_marks(x, voicesynth::true_contour(x.size(), kRate, f0, level), {}, m, why));
        double worst = 0.0;
        std::size_t steps = 0;
        for (std::size_t k = 0; k + 1 < m.size(); ++k) {
            const double p = double(m.positions[k]), q = double(m.positions[k + 1]);
            if (!m.voiced[k] || !m.voiced[k + 1] || p < (start + 0.04) * kRate || q > (end - 0.04) * kRate) continue;
            worst = std::max(worst, std::fabs((q - p) * f0(0.5 * (p + q) / kRate) / kRate - 1.0));
            ++steps;
        }
        std::printf("marks midi %.0f: %zu steps, worst %.2f %%\n", midi, steps, 100.0 * worst);
        const double expected = 0.72 * pitchsinger::midi_hz(midi);
        CHECK(double(steps) > expected - 3.0 && double(steps) < expected + 3.0);
        CHECK(worst < 0.02);
    }
    return 0;
}

int test_all_unvoiced_and_refusals() {
    const std::vector<float> hiss = pitchtest::noise(0.5, kRate, 0.1);
    const auto f0 = [](double) { return 220.0; };
    const auto silent = [](double) { return 0.0; };
    PitchMarks m;
    std::string why;
    CHECK(find_pitch_marks(hiss, voicesynth::true_contour(hiss.size(), kRate, f0, silent), {}, m, why));
    CHECK(m.size() >= 99 && m.size() <= 101);
    for (const uint8_t v : m.voiced) CHECK(!v);

    PitchMarks untouched;
    untouched.rate = 7;
    CHECK(!find_pitch_marks({}, Contour{}, {}, untouched, why));
    CHECK(!why.empty() && untouched.rate == 7);
    Contour short_contour = voicesynth::true_contour(hiss.size() / 2, kRate, f0, silent);
    why.clear();
    CHECK(!find_pitch_marks(hiss, short_contour, {}, untouched, why));
    CHECK(!why.empty() && untouched.rate == 7);
    return 0;
}

int test_voiced_on_silence_stays_valid() {
    // A tracker fault: frames called voiced over digital silence and over
    // noise. The marks must still be valid and one run.
    std::vector<float> x(kRate / 2, 0.0f);
    const std::vector<float> hiss = pitchtest::noise(0.25, kRate, 0.1);
    std::copy(hiss.begin(), hiss.end(), x.begin() + kRate / 4);
    const auto f0 = [](double) { return 150.0; };
    const auto on = [](double) { return 1.0; };
    PitchMarks m;
    std::string why;
    CHECK(find_pitch_marks(x, voicesynth::true_contour(x.size(), kRate, f0, on), {}, m, why));
    CHECK(validate_pitch_marks(m, why));
    for (std::size_t k = 0; k + 1 < m.size(); ++k) {
        CHECK(double(m.positions[k + 1] - m.positions[k]) < 3.0 * kRate / 150.0);
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_vibrato_and_glide();
    failed += test_tracked_contour_and_gap();
    failed += test_weak_fundamental_and_high_note();
    failed += test_all_unvoiced_and_refusals();
    failed += test_voiced_on_silence_stays_valid();
    if (failed == 0) std::printf("pitch marks: ok\n");
    return failed == 0 ? 0 : 1;
}
