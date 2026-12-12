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

// Reduces `count` buckets of `frames_per_bucket` frames from `first` to
// min/max pairs, reading the samples through `samples`. False, with `out`
// untouched, while the source's window is not loaded: its zeros are not the
// audio, and drawing them would show silence that is not there.
bool sample_minmax(const SampleSource& samples, model::Id source, uint16_t channel,
                   model::Frames first, double frames_per_bucket, int count, PeakPair* out);

class FinePeakSource final : public PeakSource {
public:
    // `samples` may be null: then every ask goes to `coarse`.
    FinePeakSource(const PeakSource& coarse, const SampleSource* samples)
        : coarse_(coarse), samples_(samples) {}
    void peaks(model::Id source, uint16_t channel, model::Frames first, double frames_per_bucket,
               int count, PeakPair* out) const override;
    bool ready(model::Id source) const override { return coarse_.ready(source); }

private:
    const PeakSource& coarse_;
    const SampleSource* samples_;
};

}  // namespace sonora::ui
