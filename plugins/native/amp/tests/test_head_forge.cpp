// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Forge head (heads/forge.cpp): its stages per switch position, and every
// control of its panel heard in the circuit. The circuit checks need
// dsp::CircuitCell. To wire it (plugins/native/amp/CMakeLists.txt):
//   add_executable(test_native_amp_head_forge tests/test_head_forge.cpp)
//   target_link_libraries(test_native_amp_head_forge PRIVATE sonora_native_amp sonora_dsp)
//   add_test(NAME native_amp_head_forge COMMAND test_native_amp_head_forge)
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "../src/heads/heads.h"
#include "sonora/dsp/circuit_cell.h"

namespace {

using namespace sonora;
using native::amp::HeadKnob;
using native::amp::HeadSpec;
using native::amp::HeadSwitches;

constexpr double kRate = 192000.0;
constexpr double kPi = 3.14159265358979323846;
// Supply volts, part of the routing, bright and master; see forge.cpp.
constexpr int kMostAssumed = 9;

int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL %s\n", what);
    ++failures;
}

using Controls = std::array<double, native::amp::kHeadKnobCount>;
Controls noon() {
    Controls c;
    c.fill(0.5);
    c[native::amp::at(HeadKnob::Bright)] = 0.0;
    return c;
}

HeadSwitches switches(std::uint32_t channel, bool boost = false, bool notch = false) {
    HeadSwitches s;
    s.channel = channel;
    s.boost = boost;
    s.notch = notch;
    return s;
}

int assumed_parts(const dsp::CircuitSpec& c) {
    int n = 0;
    for (const dsp::Part& p : c.part)
        n += p.kind != dsp::PartKind::End && p.value.origin == dsp::Origin::Assumed;
    return n;
}

std::uint32_t controls_of(const dsp::CircuitSpec& c) {
    std::uint32_t mask = 0;
    for (const dsp::Part& p : c.part)
        if (p.kind == dsp::PartKind::Pot) mask |= 1u << p.control;
    return mask;
}

constexpr std::uint32_t bit(HeadKnob k) { return 1u << native::amp::at(k); }

void stages() {
    const HeadSpec lead = native::amp::forge(switches(0));
    const HeadSpec boosted = native::amp::forge(switches(0, true));
    const HeadSpec clean = native::amp::forge(switches(1));
    check(lead.cells == 3 && boosted.cells == 4 && clean.cells == 2, "cells per channel and boost");
    check(native::amp::forge(switches(2)).cells == clean.cells, "a channel past the last is the last");
    check(native::amp::forge(switches(1, true)).cells == clean.cells, "boost is the lead's");

    for (const std::uint32_t channel : {0u, 1u})
        for (const bool boost : {false, true})
            for (const bool notch : {false, true}) {
                const HeadSpec h = native::amp::forge(switches(channel, boost, notch));
                std::uint32_t pre = 0;
                int guesses = assumed_parts(h.inverter);
                for (std::uint32_t i = 0; i < h.cells; ++i) {
                    pre |= controls_of(h.cell[i]);
                    guesses += assumed_parts(h.cell[i]);
                    check((controls_of(h.cell[i]) & (bit(HeadKnob::Presence) | bit(HeadKnob::Depth))) == 0,
                          "presence and depth stay in the inverter");
                }
                const std::uint32_t lead_bank = bit(HeadKnob::Gain) | bit(HeadKnob::Bass) | bit(HeadKnob::Middle) |
                                                bit(HeadKnob::Treble) | bit(HeadKnob::Master);
                const std::uint32_t clean_bank = bit(HeadKnob::Gain2) | bit(HeadKnob::Bass2) |
                                                 bit(HeadKnob::Middle2) | bit(HeadKnob::Treble2) |
                                                 bit(HeadKnob::Master2) | bit(HeadKnob::Bright);
                check(pre == (channel == 0 ? lead_bank : clean_bank), "the channel reads its own knobs, all of them");
                check(controls_of(h.inverter) == (bit(HeadKnob::Presence) | bit(HeadKnob::Depth)),
                      "the inverter reads presence and depth");
                check(guesses <= kMostAssumed, "assumed parts");
                check(h.inverter.triodes == 2 && h.inverter.outputs == 2, "a two-valve inverter, two plates");
            }
    check(lead.power.tubes_per_side == 2 && lead.power.bias_v.v == -47.0, "four power valves, fixed bias");
}

bool prepare(dsp::CircuitCell& cell, const dsp::CircuitSpec& spec, double input_v, const Controls& c) {
    const char* error = "";
    const bool ok = cell.prepare(spec, kRate, input_v, c.data(), native::amp::kHeadKnobCount, &error);
    if (!ok) std::printf("FAIL %s: %s\n", spec.name, error);
    failures += !ok;
    return ok;
}

// The preamp's small-signal level at `hz`, cell by cell, dB.
double preamp_db(const HeadSwitches& s, const Controls& c, double hz) {
    const HeadSpec h = native::amp::forge(s);
    double db = 0.0, rest = 0.0;
    for (std::uint32_t i = 0; i < h.cells; ++i) {
        dsp::CircuitCell cell;
        if (!prepare(cell, h.cell[i], rest, c)) return 0.0;
        db += 20.0 * std::log10(std::abs(cell.small_signal(hz, 0)));
        rest = cell.rest_voltage(h.cell[i].output[0]);
    }
    return db;
}

// The inverter's answer to the feedback voltage, which is where presence and
// depth act: RMS of the difference of its plates, dB.
double feedback_db(const Controls& c, double hz) {
    const HeadSpec h = native::amp::forge(switches(0));
    dsp::CircuitCell cell;
    if (!prepare(cell, h.inverter, 0.0, c)) return 0.0;
    double sum = 0.0, out[2] = {};
    const int period = static_cast<int>(kRate / hz), settle = period * 20, count = period * 10;
    for (int i = 0; i < settle + count; ++i) {
        cell.solve(0.0, 0.1 * std::sin(2.0 * kPi * hz * i / kRate), out);
        cell.commit();
        const double d = out[0] - out[1] - (cell.rest_voltage(h.inverter.output[0]) -
                                            cell.rest_voltage(h.inverter.output[1]));
        if (i >= settle) sum += d * d;
    }
    return 10.0 * std::log10(sum / count);
}

struct Heard {
    HeadKnob knob;
    std::uint32_t channel;
    double hz;
    const char* name;
};

void controls() {
    constexpr Heard kHeard[] = {
        {HeadKnob::Gain, 0, 1000, "gain"},       {HeadKnob::Bass, 0, 80, "bass"},
        {HeadKnob::Middle, 0, 500, "middle"},    {HeadKnob::Treble, 0, 4000, "treble"},
        {HeadKnob::Master, 0, 1000, "master"},   {HeadKnob::Gain2, 1, 1000, "gain 2"},
        {HeadKnob::Bass2, 1, 80, "bass 2"},      {HeadKnob::Middle2, 1, 500, "middle 2"},
        {HeadKnob::Treble2, 1, 4000, "treble 2"}, {HeadKnob::Master2, 1, 1000, "master 2"},
        {HeadKnob::Bright, 1, 5000, "bright"},
    };
    for (const Heard& h : kHeard) {
        Controls low = noon(), high = noon();
        low[native::amp::at(h.knob)] = h.knob == HeadKnob::Bright ? 0.0 : 0.2;
        high[native::amp::at(h.knob)] = h.knob == HeadKnob::Bright ? 1.0 : 0.8;
        // Up is more, for every one of them.
        check(preamp_db(switches(h.channel), high, h.hz) > preamp_db(switches(h.channel), low, h.hz) + 0.5, h.name);
    }
    check(preamp_db(switches(0, true), noon(), 1000) > preamp_db(switches(0), noon(), 1000) + 10.0,
          "boost is a gain stage more");
    check(preamp_db(switches(1, false, true), noon(), 500) < preamp_db(switches(1), noon(), 500) - 0.5,
          "notch takes the middle out");

    Controls low = noon(), high = noon();
    low[native::amp::at(HeadKnob::Presence)] = 0.0;
    high[native::amp::at(HeadKnob::Presence)] = 1.0;
    // Shunting the feedback at the top leaves less of it to reach the inverter.
    check(feedback_db(high, 5000) < feedback_db(low, 5000) - 1.0, "presence");
    low = high = noon();
    low[native::amp::at(HeadKnob::Depth)] = 0.0;
    high[native::amp::at(HeadKnob::Depth)] = 1.0;
    check(feedback_db(high, 200) > feedback_db(low, 200) + 3.0, "depth sets the feedback");
}

}  // namespace

int main() {
    stages();
    controls();
    std::printf("%s: %d failures\n", "forge", failures);
    return failures != 0;
}
