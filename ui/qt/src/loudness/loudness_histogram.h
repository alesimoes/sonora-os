// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness histogram (ADR-0354 section 6): how long the programme spent
// at each short-term loudness, in 0.5 LU bins from the absolute gate (-70
// LUFS) to 0 LUFS. Built from the history, so it covers exactly what the
// history holds and a reset empties both.
#pragma once

#include <cstddef>
#include <vector>

#include "loudness/loudness_history.h"

namespace sonora::ui {

class LoudnessHistogram {
public:
    static constexpr float kMinLufs = -70.0f;
    static constexpr float kMaxLufs = 0.0f;
    static constexpr float kBinLu = 0.5f;
    static constexpr int kBins = 140;   // (kMaxLufs - kMinLufs) / kBinLu

    LoudnessHistogram() : counts_(kBins, 0) {}

    static LoudnessHistogram from(const LoudnessHistory& history);

    // The bin a level falls in, -1 for none yet or under the gate; a level
    // above 0 LUFS lands in the top bin rather than vanishing.
    static int binFor(float lufs);
    // The loudness at the bottom edge and at the centre of a bin.
    static float binLow(int bin) { return kMinLufs + static_cast<float>(bin) * kBinLu; }
    static float binCentre(int bin) { return binLow(bin) + kBinLu * 0.5f; }

    void add(float short_term_lufs);

    const std::vector<int>& counts() const { return counts_; }
    int total() const { return total_; }
    int maxCount() const;
    // The centre of the tallest bin, -200 when nothing was counted.
    float modeLufs() const;
    // The share (0..1) of the counted samples in [low, high] LUFS, 0 when none.
    double fractionBetween(float low_lufs, float high_lufs) const;

private:
    std::vector<int> counts_;
    int total_ = 0;
};

}  // namespace sonora::ui
