// SPDX-License-Identifier: GPL-3.0-or-later
//
// Filters and equaliser: gain in dB at the marked frequency, the width Q
// gives, the two EQ types, the filters' corners and their OFF ends.
#include <cmath>

#include "fixture.h"

namespace ch_test {

using namespace sonora::native::channel;

namespace {

struct Band {
    const char* name;
    std::uint32_t gain, freq, q, bell;
    double hz;
};
const Band kBands[] = {{"LF", kLfGain, kLfFreq, kLfQ, kLfBell, 100.0},
                       {"LMF", kLmfGain, kLmfFreq, kLmfQ, kParamCount, 600.0},
                       {"HMF", kHmfGain, kHmfFreq, kHmfQ, kParamCount, 3000.0},
                       {"HF", kHfGain, kHfFreq, kHfQ, kHfBell, 6000.0}};

// Each band as a bell: the set dB at the marked frequency, boost and cut.
void gain_at_the_marked_frequency() {
    for (const Band& b : kBands) {
        for (const float g : {12.0f, -12.0f, 4.0f}) {
            Settings s = {{b.freq, float(b.hz)}, {b.gain, g}};
            if (b.bell != kParamCount) s.push_back({b.bell, 1.0f});
            const double got = gain_at(s, b.hz);
            CHECK(std::fabs(got - g) < 0.15, "%s %+.0f dB: %.2f at %.0f Hz", b.name, g, got, b.hz);
        }
    }
}

// Cookbook bell (R. Bristow-Johnson): the half-gain (dB) points are f0 / Q
// apart in the analog prototype.
void q_sets_the_width() {
    for (const Band& b : kBands) {
        if (b.hz > 3000.0) continue;  // near Nyquist the edge moves a little
        for (const float q : {0.7f, 2.0f}) {
            Settings s = {{b.freq, float(b.hz)}, {b.gain, 12.0f}, {b.q, q}};
            if (b.bell != kParamCount) s.push_back({b.bell, 1.0f});
            const double half = 1.0 / (2.0 * q), x = half + std::sqrt(1.0 + half * half);
            const double hi = gain_at(s, b.hz * x), lo = gain_at(s, b.hz / x);
            CHECK(std::fabs(hi - 6.0) < 0.5 && std::fabs(lo - 6.0) < 0.5, "%s Q %.1f: %.2f above, %.2f below", b.name,
                  q, hi, lo);
        }
    }
}

// Shelves: half the gain at the marked frequency, all of it at the end; a
// high Q digs the other side of the corner.
void shelves() {
    const Settings lf = {{kLfFreq, 200.0f}, {kLfGain, 12.0f}};
    CHECK(std::fabs(gain_at(lf, 200.0) - 6.0) < 0.3, "%.2f", gain_at(lf, 200.0));
    CHECK(std::fabs(gain_at(lf, 30.0) - 12.0) < 0.5, "%.2f", gain_at(lf, 30.0));
    CHECK(std::fabs(gain_at(lf, 4000.0)) < 0.2, "%.2f", gain_at(lf, 4000.0));
    const Settings hf = {{kHfFreq, 4000.0f}, {kHfGain, -10.0f}};
    CHECK(std::fabs(gain_at(hf, 4000.0) + 5.0) < 0.4, "%.2f", gain_at(hf, 4000.0));
    CHECK(std::fabs(gain_at(hf, 18000.0) + 10.0) < 0.5, "%.2f", gain_at(hf, 18000.0));
    CHECK(std::fabs(gain_at(hf, 200.0)) < 0.2, "%.2f", gain_at(hf, 200.0));
    Settings bumped = lf;
    bumped.push_back({kLfQ, 2.5f});
    CHECK(gain_at(bumped, 400.0) < gain_at(lf, 400.0) - 2.0, "%.2f against %.2f", gain_at(bumped, 400.0),
          gain_at(lf, 400.0));
}

// A: +-15 dB and Q up to 2.5. B: +-18 dB and Q up to 4.
void eq_types() {
    for (const float g : {18.0f, -18.0f}) {
        const Settings a = {{kLmfGain, g}}, b = {{kLmfGain, g}, {kEqType, 1.0f}};
        const double ga = gain_at(a, 600.0), gb = gain_at(b, 600.0);
        CHECK(std::fabs(std::fabs(ga) - 15.0) < 0.2, "type A: %.2f", ga);
        CHECK(std::fabs(std::fabs(gb) - 18.0) < 0.2, "type B: %.2f", gb);
    }
    const Settings wide = {{kLmfGain, 12.0f}, {kLmfQ, 4.0f}};
    Settings narrow = wide;
    narrow.push_back({kEqType, 1.0f});
    Settings at_limit = {{kLmfGain, 12.0f}, {kLmfQ, 2.5f}};
    CHECK(std::fabs(gain_at(wide, 750.0) - gain_at(at_limit, 750.0)) < 0.05, "type A stops at Q 2.5");
    CHECK(gain_at(narrow, 750.0) < gain_at(wide, 750.0) - 1.0, "type B reaches Q 4");
}

void eq_out() {
    const Settings s = {{kLmfGain, 12.0f}, {kEqIn, 0.0f}};
    CHECK(std::fabs(gain_at(s, 600.0)) < 0.01, "%.3f", gain_at(s, 600.0));
}

// Second order: Q at the corner (linear), 12 dB per octave beyond it.
void filters() {
    const struct {
        std::uint32_t freq, q;
        double corner, octave_out;
    } kFilters[] = {{kHpfFreq, kHpfQ, 200.0, 100.0}, {kLpfFreq, kLpfQ, 4000.0, 8000.0}};
    for (const auto& f : kFilters) {
        for (const float q : {0.7071f, 2.0f, 0.5f}) {
            const Settings s = {{f.freq, float(f.corner)}, {f.q, q}};
            const double got = gain_at(s, f.corner);
            CHECK(std::fabs(got - to_db(q)) < 0.2, "corner %.0f, Q %.2f: %.2f dB", f.corner, q, got);
        }
        const Settings flat = {{f.freq, float(f.corner)}};
        const double out = gain_at(flat, f.octave_out);
        CHECK(out < -11.5 && out > -14.0, "corner %.0f: %.2f an octave out", f.corner, out);
    }
    // OFF at the ends of the travel.
    CHECK(std::fabs(gain_at({{kHpfFreq, 16.0f}, {kHpfQ, 3.0f}}, 25.0)) < 0.01, "high pass not off");
    CHECK(std::fabs(gain_at({{kLpfFreq, 18000.0f}, {kLpfQ, 3.0f}}, 17000.0)) < 0.01, "low pass not off");
}

}  // namespace

void eq_tests() {
    gain_at_the_marked_frequency();
    q_sets_the_width();
    shelves();
    eq_types();
    eq_out();
    filters();
}

}  // namespace ch_test
