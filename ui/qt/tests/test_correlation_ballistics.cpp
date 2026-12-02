// SPDX-License-Identifier: GPL-3.0-or-later
//
// The correlation needle (ADR-0354 section 6): a 300 ms integration with the
// step response of a one-pole smoother, the first reading taken as it is,
// "none yet" as a gap and never as mono, and 60 seconds of trace.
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

#include "loudness/correlation_ballistics.h"

using namespace sonora::ui;

int main() {
    // No reading yet: the needle says it has none.
    {
        CorrelationBallistics c;
        CHECK(!c.valid());
        CHECK(c.value() == CorrelationBallistics::kNone);
        c.update(CorrelationBallistics::kNone, 100);
        CHECK(!c.valid());
        CHECK(c.history().size() == 1);
        CHECK(c.history().back() == CorrelationBallistics::kNone);
    }
    // Step response: 63% after one time constant, settled after five.
    {
        CorrelationBallistics c;
        c.update(0.0f, 10);
        CHECK(c.valid() && approx(c.value(), 0.0, 1e-6));   // the first reading is the needle
        for (int i = 0; i < 30; ++i) c.update(1.0f, 10);
        CHECK(approx(c.value(), 1.0 - std::exp(-1.0), 0.01));
        for (int i = 0; i < 120; ++i) c.update(1.0f, 10);
        CHECK(c.value() > 0.99f);
        // And back down to full anti-phase.
        for (int i = 0; i < 300; ++i) c.update(-1.0f, 10);
        CHECK(c.value() < -0.99f && c.value() >= -1.0f);
    }
    // The same time in coarser steps gives the same needle.
    {
        CorrelationBallistics a, b;
        a.update(0.0f, 0);
        b.update(0.0f, 0);
        for (int i = 0; i < 30; ++i) a.update(1.0f, 10);
        for (int i = 0; i < 3; ++i) b.update(1.0f, 100);
        CHECK(approx(a.value(), b.value(), 1e-4));
    }
    // A gap in the readings is a gap in the trace, and the needle restarts.
    {
        CorrelationBallistics c;
        c.update(0.8f, 100);
        c.update(CorrelationBallistics::kNone, 100);
        CHECK(!c.valid());
        CHECK(c.history().back() == CorrelationBallistics::kNone);
        c.update(-0.4f, 100);
        CHECK(c.valid() && approx(c.value(), -0.4, 1e-6));
        c.update(std::nanf(""), 100);   // not a reading either
        CHECK(!c.valid());
    }
    // The trace: one point per 100 ms, 60 seconds at most, oldest first.
    {
        CorrelationBallistics c;
        for (int i = 0; i < 100; ++i) c.update(0.5f, 10);   // one second
        CHECK(c.history().size() == 10);
        for (int i = 0; i < 7000; ++i) c.update(0.5f, 10);  // seventy more
        CHECK(static_cast<int>(c.history().size()) == CorrelationBallistics::kHistorySamples);
        CHECK(CorrelationBallistics::kHistorySamples == 600);
        const int before = c.steps();
        c.clear();
        CHECK(c.history().empty() && !c.valid());
        CHECK(c.steps() != before);
    }
    // A reading a hair outside the range is clamped, not refused.
    {
        CorrelationBallistics c;
        c.update(1.0004f, 10);
        CHECK(c.valid() && c.value() <= 1.0f);
        CorrelationBallistics d;
        d.update(1.5f, 10);
        CHECK(!d.valid());
    }
    return 0;
}
