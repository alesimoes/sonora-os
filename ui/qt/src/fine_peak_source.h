// SPDX-License-Identifier: GPL-3.0-or-later
//
// The waveform between the sample view and the peak files (ADR-0377 §5).
// The peak files' finest bucket is 256 frames (kPeakBase) and the sample
// view stops at kSampleViewMaxFpp, so between them a column was a slice of
// one 256-frame bucket: a staircase of flat steps up to 64 pixels wide.
// FinePeakSource answers those zooms from the samples themselves, reduced to
// min/max per column, and leaves every other zoom to the peak files. No file
// format changes: the samples come from the same SampleSource the sample view
// reads, from memory, on the GUI thread; never on the audio thread.
#pragma once

#include "peak_source.h"
#include "sample_view.h"

namespace sonora::ui {

// The coarsest zoom answered from the samples. Above it a view asks for more
// frames than a sample window was sized for (ADR-0096 §2); the cost of a
// wider window on the target USB stick is unmeasured (ADR-0377 "Unverified").
inline constexpr double kFinePeakMaxFpp = 64.0;

class FineWaveCache;

class FinePeakSource final : public PeakSource {
public:
    // `samples` or `cache` may be null: then every ask goes to `coarse`.
    // `dpr` is the device pixel ratio the asks are made at: a bucket of
    // `fpb` frames is a column of fpb * dpr frames a logical pixel, which is
    // what the zoom limits speak of.
    FinePeakSource(const PeakSource& coarse, FineWaveCache* cache, const SampleSource* samples,
                   double dpr = 1.0)
        : coarse_(coarse), cache_(cache), samples_(samples), dpr_(dpr >= 1.0 ? dpr : 1.0) {}
    void peaks(model::Id source, uint16_t channel, model::Frames first, double frames_per_bucket,
               int count, PeakPair* out) const override;
    bool ready(model::Id source) const override { return coarse_.ready(source); }
    // True when a bucket of `fpb` frames at `dpr` is answered from the samples.
    static bool fine_zoom(double fpb, double dpr);

private:
    const PeakSource& coarse_;
    FineWaveCache* cache_;
    const SampleSource* samples_;
    double dpr_;
};

}  // namespace sonora::ui
