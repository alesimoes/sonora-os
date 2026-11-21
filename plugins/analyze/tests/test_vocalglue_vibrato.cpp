// SPDX-License-Identifier: GPL-3.0-or-later
//
// vibrato_scale of a harmony voice (ADR-0313 §2, vibrato.h) against known
// truth: a synthetic singer whose vibrato is exactly +-30 cents at 5.5 Hz.
// The amplitude of the voice's vibrato, fitted from its own YIN track, must be
// scale * 30 cents: 0 gives a straight note, 1 the lead's own, 2 doubles it.
// The fake shifter leaves pitch alone, so the voice it returns is the warped
// lead and the checks need no Rubber Band; the real shifter then runs the
// whole thing for a third above (exit 77, ctest SKIP, when it is not built).
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>

#include "harmony_render.h"
#include "note_segmenter.h"
#include "shifter_provider.h"
#include "sonora/analyze/vocal_glue_fakes.h"
#include "vibrato.h"
#include "vocalglue_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::vgtest;
namespace vg = sonora::analyze::vocalglue;

namespace {

constexpr double kRate = 48000.0;
constexpr double kDepth = 30.0;

struct Progress final : RenderProgress {
    void on_progress(double) override {}
    bool cancelled() const override { return false; }
};

HarmonySpec spec_with(double vibrato_scale, int degree = 2) {
    HarmonySpec s;
    s.key = {0, ScaleMode::Major, 1.0};
    s.key_confirmed = true;
    HarmonyVoice v;
    v.degree_offset = degree;
    v.low_cut_hz = 20.0;
    v.humanise = {0.0, 0.0, vibrato_scale};
    s.voices = {v};
    return s;
}

struct Scene {
    std::vector<SungNote> melody;
    SungLine line;
    NoteSegmentation notes;
};

Scene make_scene(double vibrato_cents) {
    Scene sc;
    for (double m : {60.0, 64.0, 67.0}) {
        SungNote n;
        n.midi = m;
        n.seconds = 1.3;
        n.vibrato_cents = vibrato_cents;
        n.vowel = vowel_a_wide();
        sc.melody.push_back(n);
    }
    sc.line = sing(sc.melody, kRate, 3);
    vg::PyinNoteSegmenter seg;
    std::string err;
    check(seg.segment(sc.line.audio, sc.notes, err), "segmenter: " + err);
    return sc;
}

// Inner 70 % of sung note i of `x`.
double depth_of(const std::vector<float>& x, const SungLine& line, std::size_t i) {
    const std::size_t a = line.starts[i], b = line.ends[i], len = b - a;
    return vibrato_amplitude_cents(x, kRate, a + len * 15 / 100, b - len * 15 / 100);
}

// 12 % of the wanted depth, and never less than 3 cents (the measure's own
// noise on a straight note is about 1).
bool near(double got, double want) { return std::fabs(got - want) <= std::max(3.0, 0.12 * want); }

void test_measure_and_split(const Scene& sc) {
    for (std::size_t i = 0; i < sc.melody.size(); ++i) {
        const double d = depth_of(sc.line.audio.samples, sc.line, i);
        check(near(d, kDepth), "the measure reads the lead's own vibrato as " + std::to_string(d) + " cents, truth 30");
    }
    check(!sc.notes.contour_midi.empty() && sc.notes.contour_hop > 0, "the segmentation keeps its pitch track");
    std::size_t split = 0;
    for (const VocalNote& n : sc.notes.notes) {
        vg::VibratoSplit s;
        if (n.voiced && vg::split_vibrato(sc.notes, n, s)) {
            ++split;
            check(s.peak_cents > 22.0 && s.peak_cents < 36.0,
                  "the deviation of a +-30 cent vibrato peaks near 30, got " + std::to_string(s.peak_cents));
        }
    }
    check(split == sc.melody.size(), "every vibrato note is split, got " + std::to_string(split));
}

// The truth table of the plan: scale 0 -> ~0, 1 -> equal, 2 -> doubled.
void test_warp_truth(const Scene& sc) {
    const double scales[] = {0.0, 0.6, 1.0, 1.5, 2.0};
    for (double scale : scales) {
        double worst = 0.0;
        for (std::size_t i = 0; i < sc.melody.size(); ++i) {
            const std::size_t a = sc.line.starts[i];
            VocalNote span;
            for (const VocalNote& n : sc.notes.notes)
                if (n.voiced && n.start <= a + 2000 && n.end > a + 2000) span = n;
            std::vector<float> y = sc.line.audio.samples;
            std::vector<float> w;
            check(vg::warp_vibrato(sc.line.audio.samples, sc.notes, span, scale, w), "warp refused a vibrato note");
            check(w.size() == span.end - span.start, "the warped note keeps its length");
            std::copy(w.begin(), w.end(), y.begin() + static_cast<std::ptrdiff_t>(span.start));
            const double d = depth_of(y, sc.line, i);
            std::printf("vibrato scale %.1f note %zu: depth %.2f cents (want %.1f)\n", scale, i, d, scale * kDepth);
            check(near(d, scale * kDepth), "scale " + std::to_string(scale) + ": vibrato depth " + std::to_string(d) +
                                               " cents, wanted " + std::to_string(scale * kDepth));
            worst = std::max(worst, std::fabs(d - scale * kDepth));
            // Same place in time: the reading position of a zero-mean 5.5 Hz
            // deviation wanders by at most 2 * 0.5 ms from the lead's, and is
            // back on it at both ends of the note.
            double best = -2.0;
            long best_lag = 0;
            for (long lag = -96; lag <= 96; ++lag) {
                double acc = 0.0, e1 = 0.0, e2 = 0.0;
                for (std::size_t k = 2000; k + 2000 < w.size(); k += 3) {
                    const double p = w[k], q = sc.line.audio.samples[span.start + std::size_t(long(k) + lag)];
                    acc += p * q, e1 += p * p, e2 += q * q;
                }
                const double r = acc / std::sqrt(e1 * e2 + 1e-30);
                if (r > best) best = r, best_lag = lag;
            }
            check(std::labs(best_lag) <= 48, "the warped note stays in time, lag " + std::to_string(best_lag) + " samples");
        }
        std::printf("vibrato scale %.1f: worst depth error %.2f cents\n", scale, worst);
    }
}

// Through the renderer with the fake shifter (which does not move pitch).
void test_render_fake(const Scene& sc) {
    for (double scale : {0.0, 0.6, 1.5}) {
        sonora::pitch::FakePitchShifter fake;
        vg::OfflineHarmonyRenderer r;
        Progress p;
        HarmonyRenderResult out;
        std::string err;
        check(r.render(sc.line.audio, sc.notes, spec_with(scale), fake, p, out, err), "render: " + err);
        if (out.voices.empty()) return;
        check(out.vibrato_notes == sc.melody.size(), "every vibrato note is scaled, got " + std::to_string(out.vibrato_notes));
        for (std::size_t i = 0; i < sc.melody.size(); ++i) {
            const double d = depth_of(out.voices[0].samples, sc.line, i);
            check(near(d, scale * kDepth), "render scale " + std::to_string(scale) + ": depth " + std::to_string(d));
        }
    }
    // 1.0 leaves the notes alone: no warp, no count.
    sonora::pitch::FakePitchShifter fake;
    vg::OfflineHarmonyRenderer r;
    Progress p;
    HarmonyRenderResult out;
    std::string err;
    check(r.render(sc.line.audio, sc.notes, spec_with(1.0), fake, p, out, err), "render at 1: " + err);
    check(out.vibrato_notes == 0, "scale 1 warps nothing");
    // No contour (a hand-made segmentation): the notes pass as they were.
    NoteSegmentation bare = sc.notes;
    bare.contour_midi.clear();
    check(r.render(sc.line.audio, bare, spec_with(0.0), fake, p, out, err), "render without contour: " + err);
    check(out.vibrato_notes == 0, "no pitch track, no vibrato scaling");
}

void test_no_vibrato_untouched() {
    const Scene sc = make_scene(0.0);
    sonora::pitch::FakePitchShifter fake;
    vg::OfflineHarmonyRenderer r;
    Progress p;
    HarmonyRenderResult out;
    std::string err;
    check(r.render(sc.line.audio, sc.notes, spec_with(0.0), fake, p, out, err), "render: " + err);
    check(out.vibrato_notes == 0, "a lead without vibrato is not warped, got " + std::to_string(out.vibrato_notes));
}

void test_render_real(const Scene& sc) {
    for (double scale : {0.0, 1.0, 1.5}) {
        auto shifter = vg::make_real_shifter();
        vg::OfflineHarmonyRenderer r;
        Progress p;
        HarmonyRenderResult out;
        std::string err;
        check(r.render(sc.line.audio, sc.notes, spec_with(scale), *shifter, p, out, err), "real render: " + err);
        if (out.voices.empty()) return;
        const auto& v = out.voices[0].samples;
        for (std::size_t i = 0; i < sc.melody.size(); ++i) {
            const double d = depth_of(v, sc.line, i);
            std::printf("real shifter, scale %.1f note %zu: depth %.2f cents (want %.1f)\n", scale, i, d, scale * kDepth);
            check(std::fabs(d - scale * kDepth) <= std::max(4.0, 0.15 * scale * kDepth),
                  "real render scale " + std::to_string(scale) + ": depth " + std::to_string(d));
            bool in_scale = false;
            const int st = degree_shift_semitones(spec_with(scale).key, int(sc.melody[i].midi), 2, in_scale);
            const std::size_t a = sc.line.starts[i], len = sc.line.ends[i] - a;
            const double got = median_midi(v, kRate, a + len / 5, a + len - len / 5);
            check(std::fabs(got - (sc.melody[i].midi + st)) * 100.0 <= 15.0,
                  "the voice sits on its degree, off by " + std::to_string(std::fabs(got - (sc.melody[i].midi + st)) * 100.0) + " cents");
        }
    }
}

}  // namespace

int main() {
    const Scene sc = make_scene(kDepth);
    test_measure_and_split(sc);
    test_warp_truth(sc);
    test_render_fake(sc);
    test_no_vibrato_untouched();
    if (failures()) return 1;
    if (!vg::real_shifter_built()) {
        std::puts("SKIP: no Rubber Band in this build; the shifted-voice check did not run");
        return 77;
    }
    test_render_real(sc);
    if (failures()) return 1;
    std::puts("vocalglue vibrato: ok");
    return 0;
}
