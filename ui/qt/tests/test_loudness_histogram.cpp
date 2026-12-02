// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness histogram (ADR-0354 section 6): 0.5 LU bins from the absolute
// gate to 0 LUFS, "none yet" and anything under the gate left out, a level
// above 0 LUFS in the top bin, built from the history.
#include <cmath>
#include <cstdio>

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

[[maybe_unused]] static bool approx(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

#include "loudness/loudness_histogram.h"

using namespace sonora::ui;

namespace {
void push(LoudnessHistory& h, float short_term) {
    HistorySample s;
    s.short_term = short_term;
    h.push(s);
}
}  // namespace

int main() {
    CHECK(LoudnessHistogram::binFor(-70.0f) == 0);
    CHECK(LoudnessHistogram::binFor(-69.76f) == 0);
    CHECK(LoudnessHistogram::binFor(-69.5f) == 1);
    CHECK(LoudnessHistogram::binFor(-23.0f) == 94);
    CHECK(LoudnessHistogram::binFor(-0.01f) == LoudnessHistogram::kBins - 1);
    CHECK(LoudnessHistogram::binFor(3.0f) == LoudnessHistogram::kBins - 1);
    CHECK(LoudnessHistogram::binFor(-70.5f) == -1);    // under the absolute gate
    CHECK(LoudnessHistogram::binFor(-200.0f) == -1);   // none yet
    CHECK(LoudnessHistogram::binFor(std::nanf("")) == -1);
    CHECK(approx(LoudnessHistogram::binCentre(94), -22.75, 1e-6));

    // Empty: nothing counted, and it says so.
    {
        LoudnessHistogram h;
        CHECK(h.total() == 0);
        CHECK(h.modeLufs() == -200.0f);
        CHECK(h.fractionBetween(-70.0f, 0.0f) == 0.0);
    }

    LoudnessHistory history;
    for (int i = 0; i < 4; ++i) push(history, -23.0f);
    push(history, -23.2f);
    push(history, -200.0f);   // not measured
    push(history, -75.0f);    // under the gate
    push(history, 3.0f);      // over full scale: still counted
    const LoudnessHistogram h = LoudnessHistogram::from(history);
    CHECK(h.total() == 6);
    CHECK(h.counts()[94] == 4);
    CHECK(h.counts()[93] == 1);
    CHECK(h.counts()[LoudnessHistogram::kBins - 1] == 1);
    CHECK(h.maxCount() == 4);
    CHECK(approx(h.modeLufs(), -22.75, 1e-6));
    CHECK(approx(h.fractionBetween(-23.5f, -22.5f), 5.0 / 6.0, 1e-9));
    CHECK(approx(h.fractionBetween(-10.0f, -5.0f), 0.0, 1e-12));

    // A cleared history gives an empty histogram: a reset empties both.
    history.clear();
    CHECK(LoudnessHistogram::from(history).total() == 0);
    return 0;
}
