// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Channel's table: identity at the defaults, no latency, the drawn curve
// against the sound.
#include <algorithm>
#include <cmath>

#include "fixture.h"
#include "sonora/native/response.h"

namespace ch_test {

using namespace sonora::native::channel;

namespace {

void defaults_are_flat() {
    const Signal x = sine(0.5, 997.0, -12.0);
    auto p = make({});
    CHECK(p->latency() == 0, "%u", p->latency());
    const Signal y = run(*p, x);
    double worst = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) worst = std::max(worst, std::fabs(double(x[i]) - y[i]));
    CHECK(worst < 1e-6, "%.3g", worst);
}

void curve_is_the_sound() {
    const Settings s = {{kHpfFreq, 80.0f},   {kHpfQ, 1.5f},      {kLpfFreq, 12000.0f}, {kLfGain, 6.0f},
                        {kLmfGain, -9.0f},   {kLmfQ, 2.0f},      {kHmfGain, 5.0f},     {kHfGain, -4.0f},
                        {kHfBell, 1.0f}};
    float values[kParamCount];
    auto p = make(s);
    for (std::uint32_t i = 0; i < kParamCount; ++i) values[i] = p->param(i);
    const sonora::native::ParamSnapshot snap{values, kParamCount, 0.0};
    for (const float hz : {50.0f, 100.0f, 600.0f, 3000.0f, 8000.0f, 14000.0f}) {
        float drawn = 0.0f;
        sonora::native::channel_response()->frequency(snap, kFs, &hz, &drawn, 1, -1);
        const double heard = gain_at(s, hz);
        CHECK(std::fabs(heard - drawn) < 0.3, "%.0f Hz: heard %.2f, drawn %.2f", hz, heard, drawn);
    }
}

void no_heap_and_any_block() {
    const Settings s = {{kCompIn, 1.0f}, {kGateIn, 1.0f}, {kCompThreshold, -30.0f}, {kHpfFreq, 100.0f}, {kHfGain, 6.0f}};
    const Signal x = sine(0.5, 440.0, -12.0);
    long allocations = 0;
    const std::vector<sonora::native::ParamEvent> events = {
        {4800, kOrder, 1.0f}, {9600, kFilterPos, 2.0f}, {14400, kEqType, 1.0f}, {19200, kHfFreq, 2000.0f}};
    auto a = make(s), b = make(s);
    const Signal y = run(*a, x, 64, events, nullptr, &allocations);
    CHECK(allocations == 0, "%ld heap calls", allocations);
    const Signal z = run(*b, x, 480, events);
    double worst = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) worst = std::max(worst, std::fabs(double(y[i]) - z[i]));
    CHECK(worst < 1e-3, "block size changes the sound by %.3g", worst);
}

void tables() {
    defaults_are_flat();
    curve_is_the_sound();
    no_heap_and_any_block();
}

}  // namespace

void table_tests() { tables(); }

}  // namespace ch_test
