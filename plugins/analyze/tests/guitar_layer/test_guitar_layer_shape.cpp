// SPDX-License-Identifier: GPL-3.0-or-later
//
// dsp_guitar_layer_shape (plan §7), validated without listening: presence and
// air land within 1 dB of the target, the 5-9 kHz band is at most the
// tolerance over its target in every 1 s window (the fizz rule, also against
// a dark reference that pulls the ceiling down), the level sits where asked
// under the guitar, the render is bit-identical twice, muted notes are silent
// (< -90 dBFS) in their span, and detecting on the rendered layer alone gives
// back the edited note list (recall and precision >= 0.98).
#include <cmath>
#include <cstdio>
#include <string>

#include "fixture_gen.h"
#include "gl_detect.h"
#include "gl_filters.h"
#include "gl_render.h"
#include "gl_shape.h"
#include "gl_synth.h"

using namespace sonora::analyze::guitar_layer;
using namespace sonora::analyze::guitar_layer::test;
namespace api = sonora::api;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

double rms_dbfs(const std::vector<float>& x, std::int64_t first, std::int64_t last) {
    double e = 0.0;
    for (std::int64_t i = first; i < last; ++i) e += double(x[std::size_t(i)]) * x[std::size_t(i)];
    return last > first ? 10.0 * std::log10(e / double(last - first) + 1e-30) : -300.0;
}

// The monophonic part of the fixture, as a user leaves it after review: one
// note shifted up two semitones and two neighbouring notes muted.
api::LayerAnalysis edited(const Fixture& f, std::size_t& muted_second) {
    api::LayerAnalysis a = truth_document(f);
    std::vector<api::LayerNote> mono;
    for (const auto& n : a.notes)
        if (n.voices.size() == 1) mono.push_back(n);
    a.notes = mono;
    api::shift_layer_note(a.notes[3], 2);
    a.notes[6].muted = a.notes[7].muted = true;
    a.notes[6].user_edited = a.notes[7].user_edited = true;
    muted_second = 7;
    return a;
}

void fizz_holds(const std::vector<float>& x, double rate, double ceiling) {
    for (const double w : fizz_windows_db(x, rate)) {
        if (w > ceiling) std::fprintf(stderr, "  window fizz %.2f dB over ceiling %.2f dB\n", w, ceiling);
        CHECK(w <= ceiling);
    }
}

void shelves_reach_target(const Fixture& f) {
    const api::LayerAnalysis a = truth_document(f);
    std::vector<float> layer = synthesize_layer(a);
    const Bands g = measure_bands(f.audio.samples, f.audio.rate);
    const ShapeTarget t = layer_target(g, nullptr, a.settings);
    ShapeResult r;
    std::string error;
    CHECK(shape_layer(layer, f.audio.rate, t, a.settings, r, error));
    std::printf("target presence %.2f air %.2f fizz %.2f; after %.2f %.2f %.2f; gains %+.1f %+.1f cut %.1f\n",
                t.presence_db, t.air_db, t.fizz_db, r.after.presence_db, r.after.air_db, r.after.fizz_db,
                r.presence_gain_db, r.air_gain_db, r.fizz_cut_db);
    CHECK(std::fabs(r.after.presence_db - t.presence_db) <= 1.0);
    CHECK(std::fabs(r.after.air_db - t.air_db) <= 1.0);
    fizz_holds(layer, f.audio.rate, t.fizz_db + a.settings.fizz_tolerance_db);
}

Mono darkened(const Fixture& f, double corner_hz, int stages) {
    Mono ref = f.audio;
    for (int i = 0; i < stages; ++i) filter_in_place(ref.samples, {lowpass(corner_hz, 0.7071, ref.rate)});
    return ref;
}

// A reference darker than the layer: its fizz is low, so the rule cuts, and
// the written render holds the ceiling in every window.
void dark_reference_pulls_fizz_down(const Fixture& f) {
    const Mono ref = darkened(f, 5000.0, 1);
    api::LayerAnalysis a = truth_document(f);
    a.settings.fizz_tolerance_db = 0.5;
    LayerAudio out;
    std::string error;
    CHECK(render_layer(a, f.audio, &ref, out, error));
    if (!error.empty()) std::fprintf(stderr, "  %s\n", error.c_str());
    const Bands ref_bands = measure_bands(ref.samples, ref.rate);
    const ShapeTarget t = layer_target(measure_bands(f.audio.samples, f.audio.rate), &ref_bands, a.settings);
    std::printf("dark reference: fizz target %.2f dB, cut %.1f dB, air %+.1f dB\n", t.fizz_db, out.shape.fizz_cut_db,
                out.shape.air_gain_db);
    CHECK(out.shape.fizz_cut_db > 0.0);
    CHECK(!out.samples.empty());
    fizz_holds(out.samples, f.audio.rate, t.fizz_db + a.settings.fizz_tolerance_db);
}

// A reference with nothing left in 5-9 kHz (24 dB/octave from 3 kHz) sets a
// ceiling no cut reaches: the render is refused, never written above it.
void unreachable_ceiling_is_refused(const Fixture& f) {
    const Mono ref = darkened(f, 3000.0, 2);
    api::LayerAnalysis a = truth_document(f);
    a.settings.fizz_tolerance_db = 0.5;
    LayerAudio out;
    std::string error;
    CHECK(!render_layer(a, f.audio, &ref, out, error));
    CHECK(error.find("ceiling") != std::string::npos);
}

// A layer that is nothing but 5-9 kHz cannot meet a dark ceiling at any cut:
// the render is refused, never written above it.
void fizz_over_the_ceiling_is_refused() {
    const double rate = 48000.0;
    std::vector<float> layer(std::size_t(rate * 2));
    for (std::size_t i = 0; i < layer.size(); ++i)
        layer[i] = 0.3f * float(std::sin(2.0 * 3.141592653589793 * 7000.0 * double(i) / rate));
    ShapeTarget t;
    t.fizz_db = -60.0;
    api::LayerSettings s;
    s.low_cut_hz = 250.0;
    s.fizz_tolerance_db = 0.5;
    ShapeResult r;
    std::string error;
    CHECK(!shape_layer(layer, rate, t, s, r, error));
    CHECK(error.find("ceiling") != std::string::npos);
}

void level_and_determinism(const Fixture& f) {
    api::LayerAnalysis a = truth_document(f);
    a.settings.level_db = -12.0;
    LayerAudio x, y;
    std::string error;
    CHECK(render_layer(a, f.audio, nullptr, x, error));
    CHECK(render_layer(a, f.audio, nullptr, y, error));
    CHECK(x.samples == y.samples);
    const double layer = rms_dbfs(x.samples, 0, std::int64_t(x.samples.size()));
    const double guitar = rms_dbfs(f.audio.samples, 0, std::int64_t(f.audio.size()));
    CHECK(std::fabs(layer - guitar + 12.0) < 0.05);
}

void muted_notes_are_silent(const Fixture& f) {
    std::size_t second = 0;
    const api::LayerAnalysis a = edited(f, second);
    LayerAudio out;
    std::string error;
    CHECK(render_layer(a, f.audio, nullptr, out, error));
    const auto& n = a.notes[second];
    const double level = rms_dbfs(out.samples, n.start, n.end);
    if (level >= -90.0) std::fprintf(stderr, "  muted span at %.1f dBFS\n", level);
    CHECK(level < -90.0);
}

void reanalysis_gives_back_the_notes(const Fixture& f) {
    std::size_t second = 0;
    api::LayerAnalysis a = edited(f, second);
    LayerAudio out;
    std::string error;
    CHECK(render_layer(a, f.audio, nullptr, out, error));
    Mono m;
    m.rate = a.sample_rate;
    m.samples = out.samples;
    DetectResult r;
    bool cancelled = false;
    CHECK(detect_notes(m, DetectOptions{}, r, cancelled, error));
    std::vector<TruthNote> expect;
    for (const auto& n : a.notes)
        if (!n.muted) expect.push_back({n.start, n.end, {n.voices[0].semitone}, false, Kind::Single});
    const Report rep = score(expect, r.notes, m.rate);
    if (rep.single.recall() < 0.98 || rep.single.precision() < 0.98) print_notes(expect, r, m.rate);
    std::printf("re-analysis: recall %.3f precision %.3f (%d of %d)\n", rep.single.recall(), rep.single.precision(),
                rep.single.hit, rep.single.truth);
    CHECK(rep.single.recall() >= 0.98);
    CHECK(rep.single.precision() >= 0.98);
}

void nothing_to_render_is_refused(const Fixture& f) {
    api::LayerAnalysis a = truth_document(f);
    for (auto& n : a.notes) n.muted = true;
    LayerAudio out;
    std::string error;
    CHECK(!render_layer(a, f.audio, nullptr, out, error));
    CHECK(error.find("nothing to render") != std::string::npos);
}

}  // namespace

int main() {
    const Fixture f = make_fixture(48000.0, 1);
    shelves_reach_target(f);
    dark_reference_pulls_fizz_down(f);
    unreachable_ceiling_is_refused(f);
    fizz_over_the_ceiling_is_refused();
    level_and_determinism(f);
    muted_notes_are_silent(f);
    reanalysis_gives_back_the_notes(f);
    nothing_to_render_is_refused(f);
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
