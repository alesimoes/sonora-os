// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one definition of where a hit is (drum_anchor.h, ADR-0400): it moves
// with the hit, sample for sample; the live window and the offline search
// agree wherever in the attack the detector fired; the rate does not move it.
#include <cmath>
#include <cstdio>
#include <vector>

#include "sonora/dsp/drum_anchor.h"
#include "sonora/dsp/math.h"

namespace {

using namespace sonora::dsp;

int failed = 0;
void expect(bool ok, const char* what, double got = 0.0) {
    if (ok) return;
    std::printf("FAIL %s (%g)\n", what, got);
    ++failed;
}

// A kick: a falling body and a short beater click, starting at `start` s.
std::vector<float> kick(double rate, double start, double seconds) {
    std::vector<float> x(static_cast<std::size_t>(seconds * rate), 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / rate - start;
        if (t < 0.0) continue;
        const double body = std::exp(-t / 0.12) * std::sin(kTwoPi * (50.0 * t + 1.5 * (1.0 - std::exp(-t / 0.02))));
        const double click = 0.6 * std::exp(-t / 0.002) * std::sin(kTwoPi * 1800.0 * t);
        x[i] = static_cast<float>(0.7 * body + click);
    }
    return x;
}

DrumAnchor anchor(const std::vector<float>& x, double rate) {
    std::vector<float> scratch(x.size());
    return find_hit_anchor(x.data(), x.size(), rate, scratch.data());
}

}  // namespace

int main() {
    const double fs = 48000.0;
    const DrumAnchor a = anchor(kick(fs, 0.010, 0.5), fs);
    expect(a.found, "a kick has an anchor");
    expect(a.frame >= 480.0 && a.frame < 480.0 + 0.003 * fs, "the anchor is in the attack", a.frame);

    const DrumAnchor later = anchor(kick(fs, 0.010 + 137.0 / fs, 0.5), fs);
    expect(std::fabs(later.frame - a.frame - 137.0) < 0.01, "137 samples later is 137 samples later",
           later.frame - a.frame);
    const DrumAnchor half = anchor(kick(fs, 0.010 + 0.5 / fs, 0.5), fs);
    expect(std::fabs(half.frame - a.frame - 0.5) < 0.15, "half a sample is seen", half.frame - a.frame);

    // The live side: one running filter, and a window that starts up to
    // kAnchorPreMs before the anchor, or right at the first sound.
    {
        const std::vector<float> x = kick(fs, 0.010, 0.5);
        AnchorHighpass hp;
        hp.prepare(fs);
        std::vector<float> y(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) y[i] = hp.tick(x[i]);
        const std::size_t n = anchor_pre_frames(fs) + anchor_post_frames(fs);
        const std::size_t base = static_cast<std::size_t>(a.frame);
        for (std::size_t early = 24; early <= anchor_pre_frames(fs); early += 8) {
            const DrumAnchor live = anchor_in_window(y.data() + base - early, n);
            const double at = live.frame + static_cast<double>(base - early);
            expect(live.found && std::fabs(at - a.frame) < 0.01, "the live window agrees with the file", at - a.frame);
        }
    }

    for (double rate : {44100.0, 88200.0, 96000.0}) {
        const DrumAnchor r = anchor(kick(rate, 0.010, 0.5), rate);
        const double ms = 1000.0 * (r.frame / rate - a.frame / fs);
        expect(r.found && std::fabs(ms) < 0.03, "the same moment at another rate, ms", ms);
    }

    // Polarity: the same place, the other sign.
    {
        std::vector<float> x = kick(fs, 0.010, 0.5);
        for (float& v : x) v = -v;
        const DrumAnchor n = anchor(x, fs);
        expect(n.frame == a.frame && n.peak == -a.peak, "a flipped hit keeps its anchor");
    }

    expect(!anchor(std::vector<float>(4800, 0.0f), fs).found, "silence has no anchor");
    expect(!anchor(std::vector<float>(4800, 0.25f), fs).found, "a constant has no anchor");
    expect(!anchor({}, fs).found, "an empty buffer has no anchor");
    if (failed == 0) std::printf("dsp_drum_anchor: ok\n");
    return failed == 0 ? 0 : 1;
}
