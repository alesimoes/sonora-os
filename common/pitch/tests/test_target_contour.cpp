// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0360 section 3: identity where nothing is edited, the vibrato scaled or
// added, the natural defaults, continuous joins, and the refusals.
#include <algorithm>
#include <cmath>

#include "note_fixtures.h"
#include "sonora/pitch/target_contour.h"

using namespace sonora::pitch;
using namespace pitchtest;
namespace api = sonora::api;

namespace {

std::size_t frame(double seconds) { return std::size_t(std::lround(seconds * 200.0)); }

api::TuneNote edit_of(const VoiceNote& n, int target) {
    api::TuneNote e;
    e.start = n.start;
    e.end = n.end;
    e.target_cents = target;
    return e;
}

// Keeps everything the singer did.
api::TuneNote neutral(const VoiceNote& n) {
    api::TuneNote e = edit_of(n, 0);
    e.correction_pct = 0;
    e.drift_pct = 100;
    return e;
}

double shift(const TargetContour& t, std::size_t i) {
    return double(t.target_cents[i]) - double(t.source_cents[i]);
}

// Largest change of the shift between neighbouring voiced frames.
double largest_step(const TargetContour& t) {
    double worst = 0.0;
    for (std::size_t i = 1; i < t.voiced.size(); ++i)
        if (t.voiced[i] && t.voiced[i - 1]) worst = std::max(worst, std::fabs(shift(t, i) - shift(t, i - 1)));
    return worst;
}

int test_identity() {
    const Take sung = take(2.0, [](double s) { return (s < 1.0 ? 13.0 : 213.0) + vib(s, 5.5, 40.0); },
                           [](double s) { return s < 1.7; });
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(sung, a, why));
    CHECK(a.notes.size() == 2);
    TargetContour t;
    for (const bool with_neutral : {false, true}) {
        api::TuneSpec spec;
        if (with_neutral)
            for (const VoiceNote& n : a.notes) spec.notes.push_back(neutral(n));
        CHECK(target_contour(a, spec, t, why));
        CHECK(t.target_cents.size() == a.contour.frames.size() && t.rate == a.contour.rate);
        CHECK(t.target_cents == t.source_cents);
        const RenderCurves c = curves_from_target(t);
        CHECK(validate_render_curves(c, a.contour.length, why));
        for (std::size_t i = 0; i < c.frames(); ++i)
            CHECK(c.pitch_ratio[i] == 1.0f && c.formant_ratio[i] == 1.0f && c.gain[i] == 1.0f);
    }
    // One edited note: the other is untouched to the bit, and so is silence.
    api::TuneSpec spec;
    spec.notes = {neutral(a.notes[0]), edit_of(a.notes[1], 300)};
    CHECK(target_contour(a, spec, t, why));
    const std::size_t boundary = (a.notes[1].start + a.contour.hop - 1) / a.contour.hop;
    for (std::size_t i = 0; i < t.voiced.size(); ++i)
        if (i < boundary || !t.voiced[i]) CHECK(t.target_cents[i] == t.source_cents[i]);
    CHECK(std::fabs(shift(t, frame(1.4)) - 87.0) < 12.0);
    // 87 cents in over a 60 ms raised cosine: pi/2 * 87 / 13 frames = 10.5.
    CHECK(largest_step(t) < 12.0);
    return 0;
}

int test_natural_defaults() {
    // Flat of B4, drifting 40 cents, with vibrato.
    const auto sung = [](double s) { return 150.0 + 20.0 * s + vib(s, 5.5, 40.0, 0.7); };
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(take(2.0, sung), a, why));
    CHECK(a.notes.size() == 1);
    api::TuneSpec spec;
    spec.notes = {edit_of(a.notes[0], 200)};
    CHECK(spec.notes[0].correction_pct == 100 && spec.notes[0].drift_pct == 50 &&
          spec.notes[0].vibrato_pct == 100);
    TargetContour t;
    CHECK(target_contour(a, spec, t, why));
    // The note lands on the degree, half the drift remains, all the vibrato.
    double worst = 0.0;
    for (std::size_t i = 0; i < frame(2.0); ++i) {
        const double s = double(i) / 200.0;
        const double want = 200.0 + 0.5 * 20.0 * (s - 1.0) + vib(s, 5.5, 40.0, 0.7);
        worst = std::max(worst, std::fabs(double(t.target_cents[i]) - want));
    }
    std::fprintf(stderr, "natural: target within %.1f cents of the ideal\n", worst);
    CHECK(worst < 5.0);
    return 0;
}

int test_vibrato_scale() {
    for (const double hz : {4.5, 5.5, 6.0, 7.0}) {
        const auto sung = [&](double s) { return vib(s, hz, 40.0, 2.0); };
        VoiceAnalysis a;
        std::string why;
        CHECK(analyse(take(1.5, sung), a, why));
        for (const int percent : {0, 200}) {
            api::TuneSpec spec;
            spec.notes = {edit_of(a.notes[0], 0)};
            spec.notes[0].drift_pct = 100;
            spec.notes[0].vibrato_pct = percent;
            TargetContour t;
            CHECK(target_contour(a, spec, t, why));
            double worst = 0.0, step = 0.0;
            for (std::size_t i = 0; i < frame(1.5); ++i) {
                const double want = percent / 100.0 * sung(double(i) / 200.0);
                worst = std::max(worst, std::fabs(double(t.target_cents[i]) - want));
                if (i > 0) step = std::max(step, std::fabs(double(t.target_cents[i] - t.target_cents[i - 1])));
            }
            std::fprintf(stderr, "vibrato %.1f Hz at %d %%: within %.1f cents, largest step %.1f\n", hz,
                         percent, worst, step);
            CHECK(worst < 5.0);  // right up to both ends of the note
            if (percent == 0) CHECK(step < 8.0);  // ADR-0360 section 7's bar
        }
    }
    // A tracking fault is not vibrato and is not scaled.
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(take(1.0, [](double s) { return s > 0.5 && s < 0.53 ? 500.0 : 0.0; }), a, why));
    api::TuneSpec spec;
    spec.notes = {edit_of(a.notes[0], 0)};
    spec.notes[0].vibrato_pct = 0;
    TargetContour t;
    CHECK(target_contour(a, spec, t, why));
    CHECK(std::fabs(double(t.target_cents[frame(0.515)]) - 500.0) < 2.0);
    return 0;
}

int test_added_vibrato() {
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(take(2.0, [](double) { return 0.0; }), a, why));
    api::TuneSpec spec;
    spec.notes = {neutral(a.notes[0])};
    spec.notes[0].vibrato_rate_hz = 6.0;
    spec.notes[0].vibrato_depth_cents = 50;
    spec.notes[0].vibrato_delay_ms = 500;
    spec.notes[0].vibrato_attack_ms = 400;
    TargetContour t;
    CHECK(target_contour(a, spec, t, why));
    double growing = 0.0, full = 0.0;
    int crossings = 0;
    for (std::size_t i = 0; i < frame(2.0); ++i) {
        const double v = t.target_cents[i];
        if (i <= frame(0.5)) CHECK(v == 0.0);
        if (i < frame(0.6)) growing = std::max(growing, std::fabs(v));
        if (i >= frame(0.9) && i < frame(1.9)) {
            full = std::max(full, std::fabs(v));
            if (v > 0.0 && t.target_cents[i - 1] <= 0.0f) ++crossings;
        }
    }
    CHECK(growing < 10.0);
    CHECK(std::fabs(full - 50.0) < 1.0);
    CHECK(crossings >= 5 && crossings <= 6);  // 6 Hz over one second
    CHECK(std::fabs(double(t.target_cents[frame(2.0) - 1])) < 2.0);  // faded out
    CHECK(largest_step(t) < 10.0);
    TargetContour again;
    CHECK(target_contour(a, spec, again, why));
    CHECK(again.target_cents == t.target_cents);  // no random part
    return 0;
}

int test_joins() {
    // A 60 ms glide from A to B; both notes corrected the opposite way.
    const auto sung = [](double s) {
        return s < 0.77 ? 30.0 : s > 0.83 ? 170.0 : 30.0 + 140.0 * (s - 0.77) / 0.06;
    };
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(take(1.6, sung), a, why));
    CHECK(a.notes.size() == 2);
    for (const int transition : {0, 200}) {
        api::TuneSpec spec;
        spec.notes = {edit_of(a.notes[0], 0), edit_of(a.notes[1], 200)};
        spec.notes[1].transition_ms = transition;
        TargetContour t;
        CHECK(target_contour(a, spec, t, why));
        CHECK(std::fabs(shift(t, frame(0.4)) + 30.0) < 1.0);
        CHECK(std::fabs(shift(t, frame(1.2)) - 30.0) < 1.0);
        const double step = largest_step(t);
        std::fprintf(stderr, "join, transition %d ms: largest shift step %.1f cents a frame\n", transition, step);
        CHECK(step < 10.0);  // 60 cents of correction change across a 60 ms glide
        // Never turns back, beyond the 3 cents of glide tail that count as drift.
        double highest = -1000.0;
        for (std::size_t i = 0; i < frame(1.6); ++i) {
            CHECK(shift(t, i) >= highest - 3.5);
            highest = std::max(highest, shift(t, i));
        }
        // Longer transition, gentler change.
        if (transition == 200) CHECK(step < 3.0 && shift(t, frame(0.74)) > -29.0);
    }
    return 0;
}

int test_gain_and_formant() {
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(take(1.5, [](double) { return 0.0; }, [](double s) { return s < 1.2; }), a, why));
    api::TuneNote e = neutral(a.notes[0]);
    e.start = 4000;  // inside the sung note
    e.end = 12000;
    e.gain_db = -6.0;
    e.formant_cents = 100;
    api::TuneSpec spec;
    spec.notes = {e};
    TargetContour t;
    CHECK(target_contour(a, spec, t, why));
    const RenderCurves c = curves_from_target(t);
    CHECK(c.frames() == a.contour.frames.size());
    CHECK(std::fabs(c.gain[frame(0.5)] - 0.501187f) < 1e-4f);
    CHECK(std::fabs(c.formant_ratio[frame(0.5)] - std::exp2(100.0f / 1200.0f)) < 1e-5f);
    for (std::size_t i = 0; i < c.frames(); ++i) {
        if (i * a.contour.hop < e.start || i * a.contour.hop >= e.end)
            CHECK(c.gain[i] == 1.0f && c.formant_ratio[i] == 1.0f);
        CHECK(c.pitch_ratio[i] == 1.0f);
        if (i > 0) CHECK(std::fabs(c.gain[i] - c.gain[i - 1]) < 0.15f);
    }
    return 0;
}

int test_refusals() {
    VoiceAnalysis a;
    std::string why;
    CHECK(analyse(take(1.0, [](double) { return 0.0; }), a, why));
    TargetContour t;
    t.rate = 123;
    api::TuneSpec spec;
    spec.notes = {edit_of(a.notes[0], 800)};
    CHECK(!target_contour(a, spec, t, why));
    CHECK(why.find("700 cents") != std::string::npos);
    spec.notes = {edit_of(a.notes[0], 0)};
    spec.notes[0].end = a.contour.length + 1;
    CHECK(!target_contour(a, spec, t, why));
    spec.notes[0].end = 100;
    spec.notes[0].start = 100;
    CHECK(!target_contour(a, spec, t, why));
    CHECK(!target_contour(VoiceAnalysis{}, api::TuneSpec{}, t, why));
    CHECK(t.rate == 123 && t.target_cents.empty());  // untouched
    return 0;
}

}  // namespace

int main() {
    if (int r = test_identity()) return r;
    if (int r = test_natural_defaults()) return r;
    if (int r = test_vibrato_scale()) return r;
    if (int r = test_added_vibrato()) return r;
    if (int r = test_joins()) return r;
    if (int r = test_gain_and_formant()) return r;
    if (int r = test_refusals()) return r;
    std::puts("pitch_target_contour ok");
    return 0;
}
