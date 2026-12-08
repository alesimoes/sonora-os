// SPDX-License-Identifier: GPL-3.0-or-later
//
// PsolaContourShifter (ADR-0360 sections 4 and 7) through the real chain:
// pYIN, find_pitch_marks, render. The artefact bars of section 7:
//   identity    the samples outside the edited frames are the input's, exactly;
//   seam        flattening a vibrato keeps the level within 1 dB everywhere;
//   continuity  the output's f0 moves less than 8 cents between 5 ms frames;
//   no clicks   the waveform's curvature never exceeds the input's by half;
//   envelope    +-100 and +-300 cents keep the two-formant vowel's harmonics
//               within 1.5 dB RMS (2.5 dB for the worst one) of the same voice
//               sung at the target pitch.
// Every one fails on the stub this replaces: it refused to render.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/pitch/contour_shifter.h"
#include "sonora/pitch/pyin_tracker.h"
#include "synth.h"
#include "voice_synth.h"

using namespace sonora::pitch;

// A bar that does not stop the test: every figure is printed before it fails.
#define EXPECT(cond)                                                             \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            bad = 1;                                                             \
        }                                                                        \
    } while (0)

namespace {

constexpr uint32_t kRate = 48000;
constexpr std::size_t kHop = 240;

int analyse(const std::vector<float>& x, PitchMarks& marks, Contour* contour_out = nullptr) {
    Contour contour;
    std::string why;
    CHECK(PyinTracker().track(x, kRate, contour, why));
    CHECK(find_pitch_marks(x, contour, {}, marks, why));
    if (contour_out) *contour_out = contour;
    return 0;
}

// `cents` between `from` and `to` seconds, raised-cosine joins of `join`
// seconds inside that span, 1 outside it.
void shift_span(std::vector<float>& curve, double from, double to, double join,
                const std::function<double(double)>& cents) {
    for (std::size_t i = 0; i < curve.size(); ++i) {
        const double t = double(i * kHop) / kRate;
        if (t <= from || t >= to) continue;
        const double edge = join > 0.0 ? std::min(t - from, to - t) / join : 1.0;
        const double w = edge >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos(voicesynth::kPi * edge);
        curve[i] = float(std::exp2(w * cents(t) / 1200.0));
    }
}

// The samples on which pitch and formant curves are 1 on both sides.
std::vector<uint8_t> unit_samples(const RenderCurves& c, std::size_t length) {
    std::vector<uint8_t> unit(length, 1);
    for (std::size_t i = 0; i < c.frames(); ++i) {
        if (c.pitch_ratio[i] == 1.0f && c.formant_ratio[i] == 1.0f) continue;
        const std::size_t from = i == 0 ? 0 : (i - 1) * kHop + 1;
        for (std::size_t t = from; t < std::min(length, (i + 1) * kHop); ++t) unit[t] = 0;
    }
    // Identity is owed where the curves are 1 for longer than two periods
    // (contour_shifter.h); 20 ms is two periods of the lowest note here.
    const std::size_t owed = kRate / 50;
    for (std::size_t t = 0; t < length;) {
        std::size_t end = t;
        while (end < length && unit[end] == unit[t]) ++end;
        if (unit[t] && end - t < owed && t > 0 && end < length) std::fill(unit.begin() + long(t), unit.begin() + long(end), 0);
        t = end;
    }
    return unit;
}

// The curve in cents at `seconds`, linear between frames as the render reads it.
double curve_cents(const std::vector<float>& curve, double seconds) {
    const double pos = seconds * kRate / kHop;
    const std::size_t i = std::min(std::size_t(pos), curve.size() - 2);
    const double v = double(curve[i]) + (double(curve[i + 1]) - double(curve[i])) * (pos - double(i));
    return 1200.0 * std::log2(v);
}

double worst_abs(const std::vector<double>& v) {
    double w = 0.0;
    for (const double x : v) w = std::max(w, std::fabs(x));
    return w;
}

double worst_step(const std::vector<double>& v) {
    double w = 0.0;
    for (std::size_t i = 1; i < v.size(); ++i) w = std::max(w, std::fabs(v[i] - v[i - 1]));
    return w;
}

double worst_level_change(const std::vector<float>& in, const std::vector<float>& out, double from, double to) {
    const std::vector<double> a = voicesynth::level_db(in, kRate, from, to), b = voicesynth::level_db(out, kRate, from, to);
    double w = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) w = std::max(w, std::fabs(a[i] - b[i]));
    return w;
}

double mean_of(const std::vector<double>& v) {
    double sum = 0.0;
    for (const double x : v) sum += x;
    return sum / double(std::max<std::size_t>(1, v.size()));
}

// What moving a steady note by `cents` does to its level when nothing is
// wrong: the harmonics meet the formants elsewhere (the same voice sung at
// the target says how much), and each pulse is scaled by 1 / sqrt(ratio).
double due_level_change(const voicesynth::Voice& v, double f0, double cents, double seconds,
                        const std::function<double(double)>& level, double from, double to) {
    const double ratio = std::exp2(cents / 1200.0);
    const voicesynth::Voice ref =
        voicesynth::sing(seconds, kRate, [&](double) { return f0 * ratio; }, level, voicesynth::vowel_a(), 1.0, v.gain);
    return mean_of(voicesynth::level_db(ref.samples, kRate, from, to)) -
           mean_of(voicesynth::level_db(v.samples, kRate, from, to)) - 10.0 * std::log10(ratio);
}

int test_unit_curves_are_the_input() {
    int bad = 0;
    const auto f0 = [](double t) { return t < 0.6 ? 220.0 : 277.18; };
    const auto a = voicesynth::note_level(0.05, 0.5), b = voicesynth::note_level(0.7, 1.15);
    const voicesynth::Voice v = voicesynth::sing(1.2, kRate, f0, [&](double t) { return a(t) + b(t); }, voicesynth::vowel_a());
    PitchMarks marks;
    if (analyse(v.samples, marks)) return 1;
    Planar in(2, v.samples);
    for (float& s : in[1]) s *= -0.5f;
    PsolaContourShifter shifter;
    Planar out;
    std::string why;
    CHECK(shifter.render(in, kRate, marks, unit_curves(kRate, kHop, v.samples.size()), out, why));
    CHECK(out == in);
    return bad;
}

// One note of a legato line moved by a semitone: identity outside it, the
// target pitch inside it, and a glide with no step at either end.
int test_edit_inside_a_voiced_run() {
    int bad = 0;
    const auto f0 = [](double) { return 220.0; };
    const auto note_on = voicesynth::note_level(0.1, 2.3);
    const voicesynth::Voice v = voicesynth::sing(2.4, kRate, f0, note_on, voicesynth::vowel_a());
    PitchMarks marks;
    if (analyse(v.samples, marks)) return 1;
    for (const double cents : {100.0, -100.0}) {
        RenderCurves curves = unit_curves(kRate, kHop, v.samples.size());
        shift_span(curves.pitch_ratio, 0.8, 1.6, 0.06, [&](double) { return cents; });
        Planar in(2, v.samples);
        for (float& s : in[1]) s *= -0.5f;
        Planar out;
        std::string why;
        CHECK(PsolaContourShifter().render(in, kRate, marks, curves, out, why));
        CHECK(out[0].size() == v.samples.size());

        const std::vector<uint8_t> unit = unit_samples(curves, v.samples.size());
        std::size_t differing = 0, edited = 0;
        for (std::size_t i = 0; i < unit.size(); ++i) {
            differing += unit[i] && out[0][i] != in[0][i];
            edited += !unit[i] && out[0][i] != in[0][i];
            // The channels are rendered with the same grains.
            CHECK(out[1][i] == -0.5f * out[0][i]);
        }
        CHECK(differing == 0);
        CHECK(edited > kRate / 2);

        // Against the target curve itself: the join is a glide the curve asks
        // for (up to 13 cents a frame here), so what must not step is the
        // departure from it.
        const double mid = 220.0 * std::exp2(cents / 2400.0);
        std::vector<double> off = voicesynth::f0_cents(out[0], kRate, mid, 0.3, 2.1);
        double in_note = 0.0;
        for (std::size_t i = 0; i < off.size(); ++i) {
            const double t = 0.3 + 0.005 * (double(i) + 0.5);
            off[i] += cents / 2.0 - curve_cents(curves.pitch_ratio, t);
            if (t > 0.95 && t < 1.45) in_note = std::max(in_note, std::fabs(off[i]));
        }
        // Landing back on the input's cycles costs at most half a cycle over
        // the stretch, less its tapers: 5 cents on these 0.8 s.
        const double cycles = 0.8 * 220.0 * std::min(1.0, std::exp2(cents / 1200.0));
        const double landing = 1200.0 * std::log2(1.0 + 0.5 / (cycles - 12.0));
        const double click = voicesynth::sharpest(out[0], kRate, 0.3, 2.1) / voicesynth::sharpest(in[0], kRate, 0.3, 2.1);
        // The level may move by what the new pitch is due, and never dips or
        // swells past it on the way there.
        const double due = due_level_change(v, 220.0, cents, 2.4, note_on, 1.0, 1.4);
        const double got = mean_of(voicesynth::level_db(out[0], kRate, 1.0, 1.4)) - mean_of(voicesynth::level_db(in[0], kRate, 1.0, 1.4));
        const double level = worst_level_change(in[0], out[0], 0.3, 2.1);
        std::printf("psola %+.0f cents inside a run: note within %.2f cents (landing bound %.2f), off the target curve by %.2f cents, step %.2f, curvature x%.2f, level %+.2f dB (due %+.2f), worst %.2f dB\n",
                    cents, in_note, landing, worst_abs(off), worst_step(off), click, got, due, level);
        // At +100 cents the third harmonic lands on the first formant's peak
        // (699 against 700 Hz, 90 Hz wide), which the input's harmonics at 660
        // and 880 Hz never sampled: the reference gains 2.4 dB there and no
        // analysis of the input can know it. Measured: 2.2 dB short at +100,
        // 0.1 dB at -100.
        EXPECT(std::fabs(got - due) < 2.5);
        EXPECT(in_note < landing + 1.0);
        EXPECT(worst_step(off) < 8.0);
        EXPECT(click < 1.5);
        EXPECT(level < std::fabs(due) + 1.0);
    }
    return bad;
}

// ADR-0360 section 7, "seam" and "pitch continuity": a 220 Hz vowel with a
// 6 Hz +-40 cent vibrato, the vibrato taken out.
int test_vibrato_flattened() {
    int bad = 0;
    const auto vib = [](double t) { return 40.0 * std::sin(2.0 * voicesynth::kPi * 6.0 * t); };
    const auto f0 = [&](double t) { return 220.0 * std::exp2(vib(t) / 1200.0); };
    const voicesynth::Voice v = voicesynth::sing(3.0, kRate, f0, voicesynth::note_level(0.1, 2.9), voicesynth::vowel_a());
    PitchMarks marks;
    if (analyse(v.samples, marks)) return 1;
    RenderCurves curves = unit_curves(kRate, kHop, v.samples.size());
    shift_span(curves.pitch_ratio, 0.5, 2.5, 0.08, [&](double t) { return -vib(t); });
    const Planar in(1, v.samples);
    Planar out;
    std::string why;
    CHECK(PsolaContourShifter().render(in, kRate, marks, curves, out, why));

    const std::vector<uint8_t> unit = unit_samples(curves, v.samples.size());
    std::size_t differing = 0;
    for (std::size_t i = 0; i < unit.size(); ++i) differing += unit[i] && out[0][i] != in[0][i];
    EXPECT(differing == 0);

    const std::vector<double> flat = voicesynth::f0_cents(out[0], kRate, 220.0, 0.65, 2.35);
    // Outside the edit the vibrato is the input's own (7.5 cents a frame at
    // its steepest): what must not step is the departure from the target.
    std::vector<double> all = voicesynth::f0_cents(out[0], kRate, 220.0, 0.2, 2.8);
    for (std::size_t i = 0; i < all.size(); ++i) {
        const double t = 0.2 + 0.005 * (double(i) + 0.5);
        all[i] -= vib(t) + curve_cents(curves.pitch_ratio, t);
    }
    const std::vector<double> before = voicesynth::f0_cents(in[0], kRate, 220.0, 0.65, 2.35);
    const double level = worst_level_change(in[0], out[0], 0.2, 2.8);
    const double click = voicesynth::sharpest(out[0], kRate, 0.2, 2.8) / voicesynth::sharpest(in[0], kRate, 0.2, 2.8);
    std::printf("psola vibrato flattened: +-%.1f cents before, +-%.2f after, off the target by %.2f cents, step %.2f, level %.2f dB, curvature x%.2f\n",
                worst_abs(before), worst_abs(flat), worst_abs(all), worst_step(all), level, click);
    EXPECT(worst_abs(before) > 35.0);
    EXPECT(worst_abs(flat) < 3.0);
    EXPECT(worst_step(all) < 8.0);
    EXPECT(level < 1.0);
    EXPECT(click < 1.5);
    return bad;
}

// The target contour holds the correction to the last voiced frame and is
// exactly 1 on unvoiced frames (slice D2): the ratio steps at both ends of a
// note between silences. No click there, the hiss beside it untouched.
int test_ratio_steps_at_voiced_edges() {
    int bad = 0;
    const auto f0 = [](double) { return 196.0; };
    const auto level = voicesynth::note_level(0.3, 1.1, 0.01);
    voicesynth::Voice v = voicesynth::sing(1.5, kRate, f0, level, voicesynth::vowel_a());
    const std::vector<float> hiss = pitchtest::noise(0.2, kRate, 0.02);
    for (std::size_t i = 0; i < hiss.size(); ++i) {
        v.samples[std::size_t(0.08 * kRate) + i] += hiss[i];
        v.samples[std::size_t(1.14 * kRate) + i] += hiss[i];
    }
    PitchMarks marks;
    Contour contour;
    if (analyse(v.samples, marks, &contour)) return 1;
    for (const double cents : {150.0, -150.0}) {
        RenderCurves curves = unit_curves(kRate, kHop, v.samples.size());
        for (std::size_t i = 0; i < curves.frames(); ++i) {
            if (contour.frames[i].voiced) {
                curves.pitch_ratio[i] = float(std::exp2(cents / 1200.0));
                curves.formant_ratio[i] = float(std::exp2(cents / 4800.0));
            }
        }
        const Planar in(1, v.samples);
        Planar out;
        std::string why;
        CHECK(PsolaContourShifter().render(in, kRate, marks, curves, out, why));
        CHECK(out[0].size() == in[0].size());
        const std::vector<uint8_t> unit = unit_samples(curves, v.samples.size());
        std::size_t differing = 0;
        for (std::size_t i = 0; i < unit.size(); ++i) differing += unit[i] && out[0][i] != in[0][i];
        EXPECT(differing == 0);
        // The hiss, away from the note by more than a frame, is copied.
        for (std::size_t i = std::size_t(0.09 * kRate); i < std::size_t(0.27 * kRate); ++i) CHECK(out[0][i] == in[0][i]);
        for (std::size_t i = std::size_t(1.15 * kRate); i < std::size_t(1.33 * kRate); ++i) CHECK(out[0][i] == in[0][i]);

        const double target = 196.0 * std::exp2(cents / 1200.0);
        const std::vector<double> note = voicesynth::f0_cents(out[0], kRate, target, 0.4, 1.0);
        const double onset = voicesynth::sharpest(out[0], kRate, 0.28, 0.4) / voicesynth::sharpest(in[0], kRate, 0.28, 0.4);
        const double release = voicesynth::sharpest(out[0], kRate, 1.0, 1.13) / voicesynth::sharpest(in[0], kRate, 1.0, 1.13);
        const double level_change = worst_level_change(in[0], out[0], 0.3, 1.1);
        std::printf("psola %+.0f cents to the voiced edges: note within %.2f cents, curvature onset x%.2f release x%.2f, level within %.2f dB\n",
                    cents, worst_abs(note), onset, release, level_change);
        EXPECT(worst_abs(note) < 3.0);
        EXPECT(onset < 1.5 && release < 1.5);
        // Pitch and formant both moved: no reference voice to hold it to, so
        // a bound on the swing alone. A dropped or doubled cycle is 3 dB.
        EXPECT(level_change < 2.5);
    }
    return bad;
}

// ADR-0360 section 8, naturalness: the harmonics of the shifted vowel against
// the same voice, pulse for pulse as loud, sung at the target pitch. The
// harmonics within 40 dB of the strongest, below 5 kHz.
struct EnvelopeError {
    double worst = 0.0, rms = 0.0, mean = 0.0;
};

EnvelopeError envelope_error(const std::vector<float>& got_x, double got_hz, const std::vector<float>& want_x,
                             double want_hz) {
    const int count = int(5000.0 / want_hz);
    const std::vector<double> got = voicesynth::harmonics_db(got_x, kRate, got_hz, 0.7, 0.6, count);
    const std::vector<double> want = voicesynth::harmonics_db(want_x, kRate, want_hz, 0.7, 0.6, count);
    const double top = *std::max_element(want.begin(), want.end());
    EnvelopeError e;
    int used = 0;
    for (std::size_t k = 0; k < want.size(); ++k) {
        if (want[k] > top - 40.0) e.mean += got[k] - want[k], ++used;
    }
    e.mean /= used;
    for (std::size_t k = 0; k < want.size(); ++k) {
        if (want[k] <= top - 40.0) continue;
        const double d = got[k] - want[k] - e.mean;
        e.worst = std::max(e.worst, std::fabs(d));
        e.rms += d * d / used;
    }
    e.rms = std::sqrt(e.rms);
    return e;
}

int test_envelope_kept() {
    int bad = 0;
    const auto level = voicesynth::note_level(0.1, 1.3);
    for (const double f0 : {130.0, 220.0}) {
        const voicesynth::Voice v = voicesynth::sing(1.4, kRate, [&](double) { return f0; }, level, voicesynth::vowel_a());
        PitchMarks marks;
        if (analyse(v.samples, marks)) return 1;
        for (const double cents : {300.0, -300.0, 100.0, -100.0}) {
            const double ratio = std::exp2(cents / 1200.0);
            RenderCurves curves = unit_curves(kRate, kHop, v.samples.size());
            shift_span(curves.pitch_ratio, 0.0, 1.4, 0.0, [&](double) { return cents; });
            const Planar in(1, v.samples);
            Planar out;
            std::string why;
            CHECK(PsolaContourShifter().render(in, kRate, marks, curves, out, why));
            const voicesynth::Voice ref =
                voicesynth::sing(1.4, kRate, [&](double) { return f0 * ratio; }, level, voicesynth::vowel_a(), 1.0, v.gain);
            const double hz = voicesynth::steady_hz(out[0], kRate, f0 * ratio, 0.7, 0.6);
            const double off = 1200.0 * std::log2(hz / (f0 * ratio));
            const EnvelopeError e = envelope_error(out[0], hz, ref.samples, f0 * ratio);
            // The pulses come `ratio` times as often and each is scaled by
            // 1 / sqrt(ratio): against the reference, -10 log10(ratio) dB.
            const double level_off = e.mean + 10.0 * std::log10(ratio);
            std::printf("psola envelope %.0f Hz %+.0f cents: f0 %.2f cents off, harmonics rms %.2f dB worst %.2f dB, level %.2f dB off, HNR %.1f dB (input %.1f)\n",
                        f0, cents, off, e.rms, e.worst, level_off, voicesynth::hnr_db(out[0], kRate, hz, 0.7, 0.6),
                        voicesynth::hnr_db(v.samples, kRate, f0, 0.7, 0.6));
            EXPECT(std::fabs(off) < 3.0);
            EXPECT(e.rms < 1.5);
            EXPECT(e.worst < 2.5);
            EXPECT(std::fabs(level_off) < 1.5);
        }
    }
    return bad;
}

// The formant ratio moves the envelope and leaves the pitch.
int test_formant_ratio() {
    int bad = 0;
    const auto level = voicesynth::note_level(0.1, 1.3);
    const auto f0 = [](double) { return 220.0; };
    const voicesynth::Voice v = voicesynth::sing(1.4, kRate, f0, level, voicesynth::vowel_a());
    PitchMarks marks;
    if (analyse(v.samples, marks)) return 1;
    for (const double cents : {200.0, -200.0}) {
        const double ratio = std::exp2(cents / 1200.0);
        RenderCurves curves = unit_curves(kRate, kHop, v.samples.size());
        shift_span(curves.formant_ratio, 0.0, 1.4, 0.0, [&](double) { return cents; });
        const Planar in(1, v.samples);
        Planar out;
        std::string why;
        CHECK(PsolaContourShifter().render(in, kRate, marks, curves, out, why));
        const voicesynth::Voice ref = voicesynth::sing(1.4, kRate, f0, level, voicesynth::vowel_a(), ratio, v.gain);
        const std::vector<double> pitch = voicesynth::f0_cents(out[0], kRate, 220.0, 0.3, 1.1);
        const EnvelopeError e = envelope_error(out[0], 220.0, ref.samples, 220.0);
        const EnvelopeError unmoved = envelope_error(v.samples, 220.0, ref.samples, 220.0);
        std::printf("psola formant %+.0f cents: pitch within %.2f cents, harmonics rms %.2f dB worst %.2f dB (the input itself: rms %.2f worst %.2f), level %.2f dB against the scaled voice\n",
                    cents, worst_abs(pitch), e.rms, e.worst, unmoved.rms, unmoved.worst, e.mean);
        EXPECT(worst_abs(pitch) < 3.0);
        EXPECT(e.rms < 2.0 && e.rms < 0.4 * unmoved.rms);
        EXPECT(std::fabs(e.mean) < 3.0);
    }
    return bad;
}

// Marks nobody refined: every 218 samples on a 220.3 Hz tone, all voiced.
// The render still lands on pitch and the gain curve is a ramp, not a step.
int test_plain_marks_gain_and_refusals() {
    int bad = 0;
    const std::size_t length = kRate;
    Planar in(1, std::vector<float>(length));
    for (std::size_t i = 0; i < length; ++i) in[0][i] = float(0.5 * std::sin(2.0 * voicesynth::kPi * 220.3 * double(i) / kRate));
    PitchMarks marks;
    marks.rate = kRate;
    marks.length = length;
    for (std::size_t p = 100; p < length; p += 218) marks.positions.push_back(p), marks.voiced.push_back(1);

    RenderCurves curves = unit_curves(kRate, kHop, length);
    shift_span(curves.pitch_ratio, 0.3, 0.7, 0.05, [](double) { return 50.0; });
    PsolaContourShifter shifter;
    Planar out;
    std::string why;
    CHECK(shifter.render(in, kRate, marks, curves, out, why));
    const double click = voicesynth::sharpest(out[0], kRate, 0.05, 0.95) / voicesynth::sharpest(in[0], kRate, 0.05, 0.95);
    // The gain curve is a ramp between frames (its corner bends the
    // waveform; the bar of section 7 is the sample step).
    for (std::size_t i = 0; i < curves.frames(); ++i) {
        if (i * kHop > 0.4 * kRate && i * kHop < 0.6 * kRate) curves.gain[i] = 0.5f;
    }
    CHECK(shifter.render(in, kRate, marks, curves, out, why));
    const std::vector<double> note = voicesynth::f0_cents(out[0], kRate, 220.3 * std::exp2(50.0 / 1200.0), 0.42, 0.58);
    // 0.4 s inside one run: the landing may cost 0.5 / 80 of a cycle, 10 cents.
    const double landing = 1200.0 * std::log2(1.0 + 0.5 / (0.4 * 220.3 - 12.0));
    double step_in = 0.0, step_out = 0.0;
    for (std::size_t i = 1; i < length; ++i) {
        step_in = std::max(step_in, double(std::fabs(in[0][i] - in[0][i - 1])));
        step_out = std::max(step_out, double(std::fabs(out[0][i] - out[0][i - 1])));
    }
    std::printf("psola plain marks: note within %.2f cents (landing bound %.2f), curvature x%.2f, sample step x%.2f\n",
                worst_abs(note), landing, click, step_out / step_in);
    EXPECT(worst_abs(note) < landing + 1.0);
    EXPECT(click < 1.5);
    EXPECT(step_out / step_in < 1.5);
    for (std::size_t i = 0; i < length / 4; ++i) CHECK(out[0][i] == in[0][i]);
    // In the middle of the gain dip the level is half the shifted tone's.
    double peak = 0.0;
    for (std::size_t i = std::size_t(0.45 * kRate); i < std::size_t(0.55 * kRate); ++i) peak = std::max(peak, double(std::fabs(out[0][i])));
    EXPECT(peak > 0.22 && peak < 0.28);

    // Refusals leave the output alone and say why.
    Planar untouched(1, std::vector<float>(3, 7.0f));
    const Planar kept = untouched;
    RenderCurves far = unit_curves(kRate, kHop, length);
    far.pitch_ratio[10] = 1.6f;
    why.clear();
    CHECK(!shifter.render(in, kRate, marks, far, untouched, why));
    CHECK(why.find("700 cents") != std::string::npos && untouched == kept);
    Planar ragged = in;
    ragged.push_back(std::vector<float>(length - 1));
    CHECK(!shifter.render(ragged, kRate, marks, curves, untouched, why) && untouched == kept);
    CHECK(!shifter.render(Planar{}, kRate, marks, curves, untouched, why) && untouched == kept);
    CHECK(!shifter.render(in, kRate, marks, unit_curves(kRate, kHop, length / 2), untouched, why) && untouched == kept);
    Planar broken = in;
    broken[0][1000] = std::nanf("");
    why.clear();
    CHECK(!shifter.render(broken, kRate, marks, curves, untouched, why) && untouched == kept && !why.empty());
    PitchMarks unsorted = marks;
    std::swap(unsorted.positions[3], unsorted.positions[4]);
    CHECK(!shifter.render(in, kRate, unsorted, curves, untouched, why) && untouched == kept);
    return bad;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_unit_curves_are_the_input();
    failed += test_edit_inside_a_voiced_run();
    failed += test_vibrato_flattened();
    failed += test_ratio_steps_at_voiced_edges();
    failed += test_envelope_kept();
    failed += test_formant_ratio();
    failed += test_plain_marks_gain_and_refusals();
    if (failed == 0) std::printf("psola render: ok\n");
    return failed == 0 ? 0 : 1;
}
