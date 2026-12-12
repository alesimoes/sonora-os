// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0377 §5: between the sample view (4 frames a pixel) and the peak files'
// finest bucket (256), the waveform comes from the samples, so it follows the
// audio instead of a staircase of 256-frame steps; a window still loading
// falls back to the overview, never to silence.
#include <cmath>
#include <cstdio>

#include "fine_peak_source.h"

using namespace sonora::ui;

namespace {

int checks = 0;
#define OK(cond)                                                                 \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
        ++checks;                                                                \
    } while (0)

// What the peak files would give: one value over every bucket.
class Coarse final : public PeakSource {
public:
    void peaks(model::Id, uint16_t, model::Frames, double, int count, PeakPair* out) const override {
        ++calls;
        for (int i = 0; i < count; ++i) out[i] = {-0.3f, 0.3f};
    }
    mutable int calls = 0;
};

constexpr int kCols = 64;

// The longest run of equal neighbouring columns.
int longest_run(const PeakPair* p, int n) {
    int best = 1, run = 1;
    for (int i = 1; i < n; ++i) {
        run = (p[i].min == p[i - 1].min && p[i].max == p[i - 1].max) ? run + 1 : 1;
        best = run > best ? run : best;
    }
    return best;
}

int test_fine_columns_follow_the_samples() {
    const FakeSampleSource ramp(FakeSampleSource::Shape::Ramp, 4000, 0.8f);
    const Coarse coarse;
    const FinePeakSource fine(coarse, &ramp);
    for (double fpp : {16.0, 64.0}) {
        PeakPair out[kCols];
        fine.peaks(1, 0, 1000, fpp, kCols, out);
        OK(coarse.calls == 0);
        OK(longest_run(out, kCols) <= 2);  // no staircase
        // Each column is the true min/max of its frames.
        for (int i = 0; i < kCols; ++i) {
            const auto a = 1000 + static_cast<model::Frames>(std::llround(i * fpp));
            const auto b = 1000 + static_cast<model::Frames>(std::llround((i + 1) * fpp));
            float lo = ramp.at(0, a), hi = lo;
            for (model::Frames f = a + 1; f < b; ++f) {
                lo = std::fmin(lo, ramp.at(0, f));
                hi = std::fmax(hi, ramp.at(0, f));
            }
            OK(out[i].min == lo && out[i].max == hi);
        }
    }
    return 0;
}

int test_other_zooms_and_loading_use_the_overview() {
    FakeSampleSource ramp(FakeSampleSource::Shape::Ramp, 4000, 0.8f);
    const Coarse coarse;
    const FinePeakSource fine(coarse, &ramp);
    PeakPair out[kCols];
    // Coarser than kFinePeakMaxFpp, and as fine as the sample view: the overview.
    for (double fpp : {4.0, kFinePeakMaxFpp * 2, 1200.0}) {
        coarse.calls = 0;
        fine.peaks(1, 0, 0, fpp, kCols, out);
        OK(coarse.calls == 1 && out[0].max == 0.3f);
    }
    // A window still loading: the overview, not the zeros read() gave.
    ramp.set_not_ready(7);
    coarse.calls = 0;
    fine.peaks(7, 0, 1000, 16.0, kCols, out);
    OK(coarse.calls == 1);
    for (const PeakPair& p : out) OK(p.min == -0.3f && p.max == 0.3f);
    // No sample source at all.
    const FinePeakSource none(coarse, nullptr);
    coarse.calls = 0;
    none.peaks(1, 0, 1000, 16.0, kCols, out);
    OK(coarse.calls == 1);
    OK(!sample_minmax(ramp, 7, 0, 0, 16.0, kCols, out));
    return 0;
}

}  // namespace

int main() {
    if (test_fine_columns_follow_the_samples() != 0) return 1;
    if (test_other_zooms_and_loading_use_the_overview() != 0) return 1;
    std::printf("ui_fine_zoom: %d checks\n", checks);
    return 0;
}
