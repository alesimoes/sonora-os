// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0377 §5: between the sample view (4 frames a pixel) and 64 frames a
// pixel, the waveform comes from the samples, so it follows the audio instead
// of a staircase of 256-frame steps; a block still loading falls back to the
// overview, never to silence; and blocks are kept per (source, block), so
// clips far apart in one source, or more sources than fit, settle after one
// round of loads instead of evicting each other on every build.
#include <cmath>
#include <cstdio>
#include <set>
#include <utility>

#include "fine_peak_source.h"
#include "fine_wave_cache.h"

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

// A source with no file behind it.
class Unreadable final : public SampleSource {
public:
    void read(model::Id, uint16_t, model::Frames, int count, float* out) const override {
        for (int i = 0; i < count; ++i) out[i] = 0.0f;
    }
    BlockReader block_reader(model::Id) const override { return nullptr; }
};

constexpr int kCols = 64;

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
    FineWaveCache cache(nullptr);
    const FinePeakSource fine(coarse, &cache, &ramp);
    PeakPair out[kCols];
    fine.peaks(1, 0, 1000, 16.0, kCols, out);  // queues the block: the overview meanwhile
    OK(coarse.calls == 1 && out[0].max == 0.3f);
    cache.wait_idle();
    for (double fpp : {16.0, 64.0}) {
        coarse.calls = 0;
        fine.peaks(1, 0, 1000, fpp, kCols, out);
        OK(coarse.calls == 0);
        OK(longest_run(out, kCols) <= 2);  // no staircase
        for (int i = 0; i < kCols; ++i) {  // each column the true min/max of its frames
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

int test_other_zooms_and_failures_use_the_overview() {
    const FakeSampleSource ramp(FakeSampleSource::Shape::Ramp, 4000, 0.8f);
    const Coarse coarse;
    FineWaveCache cache(nullptr);
    const FinePeakSource fine(coarse, &cache, &ramp);
    PeakPair out[kCols];
    for (double fpp : {4.0, kFinePeakMaxFpp * 2, 1200.0}) {
        coarse.calls = 0;
        fine.peaks(1, 0, 0, fpp, kCols, out);
        OK(coarse.calls == 1 && out[0].max == 0.3f);
    }
    OK(cache.blocks() == 0);  // none of those asked for a block
    // The limits are in logical pixels: at dpr 2 a 32-frame device column is
    // 64 frames a pixel (fine), a 40-frame one is 80 (the overview).
    OK(FinePeakSource::fine_zoom(32.0, 2.0) && !FinePeakSource::fine_zoom(40.0, 2.0));
    OK(FinePeakSource::fine_zoom(3.0, 2.0) && !FinePeakSource::fine_zoom(2.0, 2.0));
    // A source nothing can read: the overview, and no load queued.
    const Unreadable none;
    const FinePeakSource unreadable(coarse, &cache, &none);
    coarse.calls = 0;
    unreadable.peaks(7, 0, 1000, 16.0, kCols, out);
    cache.wait_idle();
    unreadable.peaks(7, 0, 1000, 16.0, kCols, out);
    OK(coarse.calls == 2 && cache.loads() == 0);
    for (const PeakPair& p : out) OK(p.min == -0.3f && p.max == 0.3f);
    // No cache or no samples at all.
    const FinePeakSource bare(coarse, nullptr, &ramp);
    coarse.calls = 0;
    bare.peaks(1, 0, 1000, 16.0, kCols, out);
    OK(coarse.calls == 1);
    return 0;
}

// Two clips of each of 20 sources, 10 s apart, at 32 frames a pixel across
// 1500 columns, with room for only 16 blocks: the first build queues every
// block once, the second draws them all from the samples, and later builds
// load nothing.
int test_many_regions_settle() {
    const FakeSampleSource ramp(FakeSampleSource::Shape::Ramp, 4000, 0.8f);
    const Coarse coarse;
    FineWaveCache cache(nullptr, 16);
    const FinePeakSource fine(coarse, &cache, &ramp);
    constexpr int kSources = 20, kWidth = 1500;
    constexpr double kFpp = 32.0;
    const model::Frames starts[] = {48000, 48000 * 11};
    std::set<std::pair<model::Id, int64_t>> needed;
    for (model::Id s = 1; s <= kSources; ++s) {
        for (model::Frames a : starts) {
            const model::Frames b = a + static_cast<model::Frames>(kWidth * kFpp);
            for (int64_t k = a / kFineBlockFrames; k <= b / kFineBlockFrames; ++k) needed.insert({s, k});
        }
    }
    static PeakPair out[kWidth];
    int builds = 0;
    for (; builds < 5; ++builds) {
        cache.begin_build();
        coarse.calls = 0;
        for (model::Id s = 1; s <= kSources; ++s) {
            for (model::Frames a : starts) fine.peaks(s, 0, a, kFpp, kWidth, out);
        }
        if (coarse.calls == 0) break;
        cache.wait_idle();
    }
    OK(builds == 1);                         // one build loading, the next all fine
    OK(cache.loads() == needed.size());      // each block read once
    for (int i = 0; i < 3; ++i) {
        cache.begin_build();
        for (model::Id s = 1; s <= kSources; ++s) {
            for (model::Frames a : starts) fine.peaks(s, 0, a, kFpp, kWidth, out);
        }
    }
    cache.wait_idle();
    OK(cache.loads() == needed.size());      // idle: nothing read again
    return 0;
}

}  // namespace

int main() {
    if (test_fine_columns_follow_the_samples() != 0) return 1;
    if (test_other_zooms_and_failures_use_the_overview() != 0) return 1;
    if (test_many_regions_settle() != 0) return 1;
    std::printf("ui_fine_zoom: %d checks\n", checks);
    return 0;
}
