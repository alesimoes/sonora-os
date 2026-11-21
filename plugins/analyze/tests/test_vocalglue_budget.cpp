// SPDX-License-Identifier: GPL-3.0-or-later
//
// The harmony render time (plan §5, §9): the target is 2 voices on a 4-minute
// take in under 60 s. This renders the default preset (third above, sixth
// below) over a sung line of SONORA_VG_BUDGET_SECONDS (default 240; 30 under
// SONORA_DSP_QUICK) with the product path (segmenter, renderer, real shifter)
// and scales the time to 240 s. The figure goes to stdout for the PR. It
// depends on the clock by nature, so it carries the `timing` label and runs
// serial; its assertion is a generous 2x of the target, because a loaded
// shared runner is not the owner's machine: the 60 s target itself is a
// number to report, and the report says when it is missed.
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include "harmony_render.h"
#include "note_segmenter.h"
#include "shifter_provider.h"
#include "vocalglue_synth.h"

using namespace sonora::analyze;
using namespace sonora::analyze::vgtest;
namespace vg = sonora::analyze::vocalglue;

namespace {
double since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}
struct Quiet final : RenderProgress {
    void on_progress(double) override {}
    bool cancelled() const override { return false; }
};
}  // namespace

int main() {
    if (!vg::real_shifter_built()) {
        std::puts("SKIP: no Rubber Band in this build; nothing to time");
        return 77;
    }
    double seconds = quick() ? 30.0 : 240.0;
    if (const char* e = std::getenv("SONORA_VG_BUDGET_SECONDS")) seconds = std::atof(e);
    // About half of a song is sung: 0.7 s notes and 0.5 s of breath and rest.
    std::vector<SungNote> song;
    double t = 0.0;
    for (int i = 0; t < seconds - 1.2; ++i) {
        SungNote n;
        const int steps[] = {0, 2, 4, 5, 7, 9, 11, 12};
        n.midi = 60 + steps[i % 8];
        n.seconds = 0.5 + 0.1 * double(i % 5);
        n.vowel = (i % 2) ? vowel_i() : vowel_a();
        n.vibrato_cents = (i % 3 == 0) ? 25.0 : 0.0;
        song.push_back(n);
        t += n.seconds + 0.14 + 0.2;
    }
    SungLine line = sing(song, 48000.0, 9, 0.34);
    const double audio_s = double(line.audio.samples.size()) / 48000.0;

    const auto t0 = std::chrono::steady_clock::now();
    vg::PyinNoteSegmenter seg;
    NoteSegmentation notes;
    std::string err;
    check(seg.segment(line.audio, notes, err), "segment: " + err);
    const double t_seg = since(t0);

    HarmonySpec spec;
    spec.key = {0, ScaleMode::Major, 1.0};
    spec.key_confirmed = true;
    spec.voices = harmony_preset(HarmonyPreset::ThirdAboveSixthBelow);
    auto shifter = vg::make_real_shifter();
    vg::OfflineHarmonyRenderer r;
    Quiet q;
    HarmonyRenderResult out;
    const auto t1 = std::chrono::steady_clock::now();
    check(r.render(line.audio, notes, spec, *shifter, q, out, err), "render: " + err);
    const double t_render = since(t1);

    std::size_t voiced = 0;
    for (const auto& n : notes.notes) voiced += n.voiced ? 1 : 0;
    const double total = t_seg + t_render;
    const double at240 = total * 240.0 / audio_s;
    std::printf("harmony budget: %.0f s of audio, %zu notes, 2 voices: segment %.2f s + render %.2f s = %.2f s;"
                " scaled to 240 s: %.1f s (target 60 s)%s\n",
                audio_s, voiced, t_seg, t_render, total, at240, at240 > 60.0 ? "  UNMET PLAN BAR" : "");
    check(at240 <= 120.0, "the render is within 2x of the 60 s target, scaled " + std::to_string(at240) + " s");
    return failures() == 0 ? 0 : 1;
}
