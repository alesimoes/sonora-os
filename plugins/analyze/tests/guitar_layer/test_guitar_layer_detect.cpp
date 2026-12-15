// SPDX-License-Identifier: GPL-3.0-or-later
//
// dsp_guitar_layer_detect (plan §7): the quality gate of the note detection
// on the distorted fixture. Single notes and power chords (root) at recall
// and precision >= 0.95 / 0.90, palm mute right >= 85 %, onset error median
// <= 10 ms and p95 <= 25 ms; 3+ voices reported, not gated. Also: the same
// input gives the same notes, silence gives none, and a raised cancel flag
// stops the run. SONORA_DSP_QUICK=1 plays the part once instead of twice.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "fixture_gen.h"
#include "gl_detect.h"

using namespace sonora::analyze::guitar_layer;
using namespace sonora::analyze::guitar_layer::test;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool quick() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

DetectResult detect(const Mono& m) {
    DetectResult r;
    bool cancelled = false;
    std::string error;
    CHECK(detect_notes(m, DetectOptions{}, r, cancelled, error));
    CHECK(!cancelled);
    return r;
}

void print(const char* what, const Score& s) {
    std::printf("%-7s truth %3d detected %3d hit %3d  recall %.3f  precision %.3f\n", what, s.truth, s.detected, s.hit,
                s.recall(), s.precision());
}

void quality_gate(const Fixture& f) {
    // Timing is reported for the plan's bound (§5), never gated: a wall clock
    // must not decide a test.
    const auto t0 = std::chrono::steady_clock::now();
    const DetectResult r = detect(f.audio);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const Report rep = score(f.truth, r.notes, f.audio.rate);
    std::printf("fixture %.1f s at %.0f Hz analysed in %.2f s; %zu notes\n", double(f.audio.size()) / f.audio.rate,
                f.audio.rate, secs, r.notes.size());
    // Every unmatched or muted note, so a failing gate says which kind went wrong.
    for (const auto& n : r.notes)
        if (n.muted || n.voices.empty())
            std::printf("  muted at %.3f s: %zu voices, root %d, confidence %.2f\n", double(n.start) / f.audio.rate,
                        n.voices.size(), n.voices.empty() ? 0 : n.voices[0].semitone, n.confidence);
    print("single", rep.single);
    print("power", rep.power);
    print("poly", rep.poly);
    std::printf("palm mute %d / %d; onset error median %.1f ms, p95 %.1f ms\n", rep.palm_right, rep.palm_judged,
                rep.median_onset_ms(), rep.p95_onset_ms());
    CHECK(rep.single.recall() >= 0.95);
    CHECK(rep.single.precision() >= 0.95);
    CHECK(rep.power.recall() >= 0.90);
    CHECK(rep.power.precision() >= 0.90);
    CHECK(rep.palm_judged > 0 && double(rep.palm_right) / rep.palm_judged >= 0.85);
    CHECK(rep.median_onset_ms() <= 10.0);
    CHECK(rep.p95_onset_ms() <= 25.0);
    for (const auto& n : r.notes) {
        CHECK(n.muted == (n.confidence < 0.6));
        if (n.voices.size() == 4) CHECK(n.confidence <= 0.5);   // past a power chord's three
    }
}

void same_input_same_notes(const Fixture& f) {
    const DetectResult a = detect(f.audio), b = detect(f.audio);
    CHECK(a.notes == b.notes);
}

// QA 8.5: silence and near-silence give zero notes and say so.
void silence_gives_no_notes() {
    Mono m;
    m.rate = 48000.0;
    m.samples.assign(48000 * 3, 0.0f);
    DetectResult r = detect(m);
    CHECK(r.notes.empty());
    CHECK(!r.messages.empty() && r.messages[0].find("No notes") != std::string::npos);
    std::uint64_t s = 3;
    for (float& v : m.samples) {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        v = 1e-6f * float(double(s >> 11) / 9007199254740992.0 - 0.5);
    }
    r = detect(m);
    CHECK(r.notes.empty());
}

// QA 8.3: a raised flag stops the run and reports it.
// A note whose 2nd harmonic is louder than its fundamental (a bridge pickup
// through distortion does this) must still be reported at the fundamental:
// salience sums every partial of a candidate, and the octave above owns only
// the even ones.
void loud_second_harmonic_is_not_an_octave_error() {
    const double rate = 48000.0, freqs[] = {110.0, 146.83, 196.0};
    const double amps[] = {0.3, 1.0, 0.5, 0.3, 0.2, 0.1};
    const std::size_t note = std::size_t(rate * 0.8);
    Mono m;
    m.rate = rate;
    m.samples.assign(note * 3 + std::size_t(rate * 0.2), 0.0f);
    for (int k = 0; k < 3; ++k)
        for (std::size_t i = 0; i < note; ++i) {
            const double t = double(i) / rate;
            double v = 0.0;
            for (int h = 0; h < 6; ++h) v += amps[h] * std::sin(2.0 * 3.141592653589793 * (h + 1) * freqs[k] * t);
            m.samples[std::size_t(k) * note + i] = float(0.15 * v * std::exp(-2.0 * t));
        }
    const DetectResult r = detect(m);
    CHECK(r.notes.size() >= 3);
    for (const auto& n : r.notes) {
        const int k = std::min<int>(2, int(n.start / std::int64_t(note)));
        const double off = 1200.0 * std::log2(n.voices[0].hz / freqs[k]);
        if (std::fabs(off) >= 50.0) std::fprintf(stderr, "  note at %lld: %.1f Hz, truth %.1f Hz\n",
                                                 static_cast<long long>(n.start), n.voices[0].hz, freqs[k]);
        CHECK(std::fabs(off) < 50.0);
    }
}

void cancel_stops(const Fixture& f) {
    std::atomic<bool> stop{true};
    DetectOptions o;
    o.cancel = &stop;
    DetectResult r;
    bool cancelled = false;
    std::string error;
    CHECK(!detect_notes(f.audio, o, r, cancelled, error));
    CHECK(cancelled);
}

}  // namespace

int main() {
    const Fixture f = make_fixture(48000.0, quick() ? 1 : 2);
    quality_gate(f);
    same_input_same_notes(f);
    silence_gives_no_notes();
    loud_second_harmonic_is_not_an_octave_error();
    cancel_stops(f);
    // QA 8.4: the gate holds at 44.1 and 96 kHz too.
    if (!quick()) {
        quality_gate(make_fixture(44100.0, 1, 5));
        quality_gate(make_fixture(96000.0, 1, 9));
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
