// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dynamics graph's series (ADR-0354 section 6): the short-term loudness
// and the running range cut from the history into columns, oldest first, the
// newest column the last samples; a column with no measurement says so, and
// a range without an integrated reading is none, not zero.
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

#include "loudness/dynamics_history.h"

using namespace sonora::ui;

int main() {
    // Twenty samples (ten seconds): short-term -30 .. -11, a range from the
    // eleventh on, once the integrated loudness exists.
    LoudnessHistory history;
    for (int i = 0; i < 20; ++i) {
        HistorySample s;
        s.short_term = -30.0f + static_cast<float>(i);
        if (i >= 10) {
            s.integrated = -20.0f;
            s.range_lu = static_cast<float>(i) * 0.1f;
        }
        history.push(s);
    }
    const DynamicsSeries d = dynamics_series(history, 10, 5);
    CHECK(d.short_term.size() == 5 && d.range_lu.size() == 5);
    CHECK(approx(d.short_term[0], -28.5, 1e-4));   // samples 0..3, the oldest
    CHECK(approx(d.short_term[4], -12.5, 1e-4));   // samples 16..19, the newest
    CHECK(d.range_lu[0] == -1.0f);                 // no integrated yet: none, not 0
    CHECK(d.range_lu[1] == -1.0f);
    CHECK(approx(d.range_lu[2], 1.1, 1e-4));       // samples 8..11: the newest valid is 11
    CHECK(approx(d.range_lu[4], 1.9, 1e-4));
    CHECK(d.any());
    CHECK(approx(d.low, -28.5, 1e-4) && approx(d.high, -12.5, 1e-4));

    // A short history: the older columns are empty, the newest holds what there is.
    LoudnessHistory few;
    for (int i = 0; i < 4; ++i) {
        HistorySample s;
        s.short_term = -20.0f;
        few.push(s);
    }
    const DynamicsSeries e = dynamics_series(few, 10, 5);
    for (int c = 0; c < 4; ++c) CHECK(e.short_term[static_cast<std::size_t>(c)] == -200.0f);
    CHECK(approx(e.short_term[4], -20.0, 1e-5));
    CHECK(approx(e.low, -20.0, 1e-5) && approx(e.high, -20.0, 1e-5));

    // Nothing measured: no extent, and any() says so.
    LoudnessHistory none;
    HistorySample blank;
    none.push(blank);
    const DynamicsSeries n = dynamics_series(none, 10, 5);
    CHECK(!n.any());
    CHECK(n.low == -200.0f && n.high == -200.0f);

    // A degenerate request is empty, not a division by zero.
    CHECK(dynamics_series(history, 0, 5).short_term.empty());
    CHECK(dynamics_series(history, 10, 0).short_term.empty());
    // A period longer than the history keeps the newest in the last column.
    const DynamicsSeries wide = dynamics_series(history, 3600, 6);
    CHECK(wide.short_term.size() == 6);
    CHECK(wide.short_term[0] == -200.0f);
    return 0;
}
