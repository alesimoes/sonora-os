// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ends of the travel: every band at both ends of its frequency knob, the
// high shelf where the matched design used to fail, and the settings the
// other files leave at their middle.
#include <cmath>

#include "fixture.h"
#include "sonora/native/response.h"

namespace ch_test {

using namespace sonora::native::channel;

namespace {

void bands_at_the_ends_of_their_travel() {
    const struct {
        const char* name;
        std::uint32_t gain, freq, bell;
        float lo, hi;
    } kEnds[] = {{"LF", kLfGain, kLfFreq, kLfBell, 30.0f, 450.0f},
                 {"LMF", kLmfGain, kLmfFreq, kParamCount, 200.0f, 2500.0f},
                 {"HMF", kHmfGain, kHmfFreq, kParamCount, 600.0f, 7000.0f},
                 {"HF", kHfGain, kHfFreq, kHfBell, 1500.0f, 16000.0f}};
    for (const auto& b : kEnds) {
        for (const float hz : {b.lo, b.hi}) {
            for (const float g : {18.0f, -18.0f}) {
                Settings bell = {{kEqType, 1.0f}, {b.freq, hz}, {b.gain, g}};
                if (b.bell != kParamCount) {
                    // Outer bands: the shelf is half its knob at the mark.
                    const double shelf = gain_at(bell, hz);
                    CHECK(std::fabs(shelf - g / 2.0) < 0.3, "%s shelf %+.0f at %.0f Hz: %.2f", b.name, g, hz, shelf);
                    bell.push_back({b.bell, 1.0f});
                }
                const double got = gain_at(bell, hz);
                CHECK(std::fabs(got - g) < 0.3, "%s bell %+.0f at %.0f Hz: %.2f", b.name, g, hz, got);
            }
        }
    }
}

// HF shelf, type B, 12 kHz, Q 4, +-18 dB: the analog prototype is 27 dB at
// 23 kHz. The unrepaired matched design put a pole (or zero) on the unit
// circle and read +-44 dB there.
void high_shelf_stays_bounded_at_nyquist() {
    for (const float g : {18.0f, -18.0f}) {
        const Settings s = {{kEqType, 1.0f}, {kHfFreq, 12000.0f}, {kHfQ, 4.0f}, {kHfGain, g}};
        const double mark = gain_at(s, 12000.0), top = gain_at(s, 23000.0);
        CHECK(std::fabs(mark - g / 2.0) < 0.3, "%+.0f dB: %.2f at the mark", g, mark);
        CHECK(std::fabs(top) > 20.0 && std::fabs(top) < 30.0, "%+.0f dB: %.2f at 23 kHz", g, top);
        float values[kParamCount];
        auto p = make(s);
        for (std::uint32_t i = 0; i < kParamCount; ++i) values[i] = p->param(i);
        const sonora::native::ParamSnapshot snap{values, kParamCount, 0.0};
        const float hz = 23000.0f;
        float drawn = 0.0f;
        sonora::native::channel_response()->frequency(snap, kFs, &hz, &drawn, 1, -1);
        CHECK(std::fabs(top - drawn) < 0.5, "heard %.2f, drawn %.2f", top, drawn);
        const float high = 21000.0f;
        sonora::native::channel_response()->frequency(snap, 44100.0, &high, &drawn, 1, -1);
        CHECK(std::fabs(drawn) < 30.0, "44.1 kHz: %.2f dB at 21 kHz", drawn);
    }
}

double settled_change(const Settings& s, double in_db) {
    const Signal x = square(1.0, 200.0, in_db);
    return level_change_db(x, run(s, x));
}

void compressor_ends() {
    const Settings base = {{kCompIn, 1.0f}, {kCompSoft, 0.0f}, {kCompRatio, 4.0f}};
    const auto with = [&](std::uint32_t id, float v) {
        Settings s = base;
        s.push_back({id, v});
        return s;
    };
    const double low = settled_change(with(kCompThreshold, -40.0f), -10.0);
    CHECK(std::fabs(low + 22.5) < 0.2, "threshold -40: %.2f", low);
    CHECK(std::fabs(settled_change(with(kCompThreshold, 0.0f), -3.0)) < 0.1, "threshold 0");
    const double up = settled_change(with(kCompMakeup, 24.0f), -30.0);
    CHECK(std::fabs(up - 24.0) < 0.1, "make-up 24: %.2f", up);
    Settings dry = with(kCompThreshold, -40.0f);
    dry.push_back({kCompMix, 0.0f});
    CHECK(std::fabs(settled_change(dry, -10.0)) < 0.01, "mix 0");
    Settings unity = with(kCompThreshold, -40.0f);
    unity.push_back({kCompRatio, 1.0f});
    CHECK(std::fabs(settled_change(unity, -10.0)) < 0.1, "ratio 1");
}

void gate_range_and_hysteresis_ends() {
    const Settings gate = {{kGateIn, 1.0f}, {kGateMode, 0.0f}, {kGateThreshold, -40.0f}};
    Settings none = gate;
    none.push_back({kGateRange, 0.0f});
    CHECK(std::fabs(settled_change(none, -55.0)) < 0.01, "range 0");
    // Opened at -20, then 15 dB under the threshold.
    for (const float hysteresis : {20.0f, 0.0f}) {
        Settings s = gate;
        s.push_back({kGateHysteresis, hysteresis});
        const Signal x = concat(square(0.5, 200.0, -20.0), square(3.0, 200.0, -55.0));
        const double g = level_change_db(x, run(s, x));
        if (hysteresis > 15.0f) CHECK(std::fabs(g) < 0.1, "hysteresis 20: %.2f", g);
        else CHECK(g < -39.0, "hysteresis 0: %.2f", g);
    }
}

// Feed "key" filters the side chain too; feed "path" leaves it alone.
void filters_on_an_external_key() {
    const Signal x = sine(2.0, 4000.0, -20.0), key = sine(2.0, 100.0, -10.0);
    for (const float feed : {0.0f, 2.0f}) {
        auto p = make({{kCompIn, 1.0f}, {kCompThreshold, -30.0f}, {kCompRatio, 100.0f}, {kCompSoft, 0.0f},
                       {kCompFast, 1.0f}, {kExternalSc, 1.0f}, {kHpfFreq, 500.0f}, {kFilterPos, feed}});
        const double g = level_change_db(x, run(*p, x, 128, {}, &key));
        if (feed > 1.0f) CHECK(std::fabs(g) < 0.3, "key filtered: %.2f", g);
        else CHECK(g < -17.0, "key unfiltered: %.2f", g);
    }
}

// With the filters feeding the EQ, "EQ in" takes out the bands only.
void filters_stay_with_the_eq_out() {
    const double hp = gain_at({{kHpfFreq, 500.0f}}, 100.0);
    const double out = gain_at({{kHpfFreq, 500.0f}, {kFilterPos, 1.0f}, {kEqIn, 0.0f}}, 100.0);
    CHECK(std::fabs(out - hp) < 0.1, "%.2f against %.2f", out, hp);
}

void bypass_is_the_input() {
    const Signal x = sine(0.3, 700.0, -12.0);
    const Signal y = run({{kBypass, 1.0f}, {kInput, 12.0f}, {kLmfGain, 12.0f}, {kCompIn, 1.0f},
                          {kCompThreshold, -40.0f}}, x);
    double worst = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) worst = std::fmax(worst, std::fabs(double(x[i]) - y[i]));
    CHECK(worst == 0.0, "%.3g", worst);
}

}  // namespace

void controls_tests() {
    bands_at_the_ends_of_their_travel();
    high_shelf_stays_bounded_at_nyquist();
    compressor_ends();
    gate_range_and_hysteresis_ends();
    filters_on_an_external_key();
    filters_stay_with_the_eq_out();
    bypass_is_the_input();
}

}  // namespace ch_test
