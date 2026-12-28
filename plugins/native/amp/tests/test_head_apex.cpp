// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "apex" head's circuit, stage by stage and knob by knob (ADR-0417): the
// operating points against the voltages printed on the drawing the note's
// section 7 cites, each control's effect in its own stage, and the sign of
// presence and resonance in the inverter. No power stage and no engine: the
// inverter's feedback is driven by hand.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <set>
#include <string>

#include "../src/heads/heads.h"
#include "sonora/dsp/circuit_cell.h"

namespace {

using namespace sonora;
namespace amp = sonora::native::amp;
using amp::HeadKnob;
using amp::HeadSpec;

constexpr double kRate = 192000.0;
constexpr double kPi = 3.14159265358979323846;
int failures = 0;

void check(bool ok, const std::string& what, double value) {
    std::printf("%s %s: %g\n", ok ? "ok  " : "FAIL", what.c_str(), value);
    failures += ok ? 0 : 1;
}

HeadSpec spec_of(std::uint32_t channel) {
    amp::HeadSwitches sw;
    sw.channel = channel;
    return amp::apex(sw);
}

bool prepare(dsp::CircuitCell& cell, const dsp::CircuitSpec& spec, double input_v, const amp::HeadKnobs& k) {
    const char* error = "";
    const bool ok = cell.prepare(spec, kRate, input_v, k.pos.data(), amp::kHeadKnobCount, &error);
    if (!ok) check(false, std::string(spec.name) + ": " + error, 0.0);
    return ok;
}

void operating_points() {
    for (std::uint32_t channel = 0; channel < 3; ++channel) {
        const HeadSpec h = spec_of(channel);
        double in = 0.0;
        for (std::uint32_t i = 0; i < h.cells; ++i) {
            dsp::CircuitCell cell;
            if (!prepare(cell, h.cell[i], in, {})) return;
            in = cell.rest_voltage(h.cell[i].output[0]);
        }
        dsp::CircuitCell inverter;
        prepare(inverter, h.inverter, in, {});
    }
}

// Channel 3's triodes in order, plate and cathode volts (note section 7). The
// follower's plate is the rail: not printed. V2A's cathode: see heads/apex.cpp.
void printed_voltages() {
    struct Printed {
        std::uint32_t cell, triode;
        double plate, cathode;
    };
    static const Printed kPrinted[] = {{0, 0, 142, 1.11}, {1, 0, 190, 1.45}, {2, 0, 230, 2.04}, {3, 0, 175, 1.30},
                                       {4, 0, 185, 1.38}, {5, 0, 205, 1.77}, {5, 1, 0, 105}};
    const HeadSpec h = spec_of(2);
    double in = 0.0;
    std::uint32_t next = 0;
    for (std::uint32_t i = 0; i < h.cells; ++i) {
        dsp::CircuitCell cell;
        if (!prepare(cell, h.cell[i], in, {})) return;
        in = cell.rest_voltage(h.cell[i].output[0]);
        for (; next < sizeof kPrinted / sizeof kPrinted[0] && kPrinted[next].cell == i; ++next) {
            const Printed& p = kPrinted[next];
            const dsp::TriodeAt& t = h.cell[i].triode[p.triode];
            const std::string n = std::string(h.cell[i].name) + " triode " + std::to_string(p.triode);
            const double vp = cell.rest_voltage(t.plate), vk = cell.rest_voltage(t.cathode);
            if (p.plate > 0) check(std::abs(vp - p.plate) <= 0.15 * p.plate, n + " plate volts", vp);
            check(std::abs(vk - p.cathode) <= 0.15 * p.cathode, n + " cathode volts", vk);
        }
    }
}

std::set<std::uint32_t> controls_read(const HeadSpec& h) {
    std::set<std::uint32_t> read;
    const auto add = [&read](const dsp::CircuitSpec& s) {
        for (const dsp::Part& p : s.part)
            if (p.kind == dsp::PartKind::Pot) read.insert(p.control);
    };
    for (std::uint32_t i = 0; i < h.cells; ++i) add(h.cell[i]);
    add(h.inverter);
    return read;
}

// The panel draws three banks of six and one depth: each channel reads its own
// bank and depth, and nothing else.
void every_drawn_control_is_read() {
    static const HeadKnob kBank[] = {HeadKnob::Gain,   HeadKnob::Bass,     HeadKnob::Middle,
                                     HeadKnob::Treble, HeadKnob::Presence, HeadKnob::Master};
    for (std::uint32_t channel = 0; channel < 3; ++channel) {
        std::set<std::uint32_t> want{amp::at(HeadKnob::Depth)};
        for (HeadKnob k : kBank) want.insert(amp::at(amp::channel_knob(k, channel)));
        const auto read = controls_read(spec_of(channel));
        check(read == want, "channel " + std::to_string(channel + 1) + " controls read",
              static_cast<double>(read.size()));
    }
}

double gain_db(const HeadSpec& h, std::uint32_t cell, HeadKnob knob, double pos, double hz) {
    amp::HeadKnobs k;
    k.pos[amp::at(knob)] = pos;
    dsp::CircuitCell c;
    // Rest voltage of the source does not move a small-signal figure: every
    // cell's input is behind a capacitor or is the passive stack.
    if (!prepare(c, h.cell[cell], 0.0, k)) return 0.0;
    return 20.0 * std::log10(std::abs(c.small_signal(hz, 0)) + 1e-12);
}

void knobs_of_the_preamp() {
    for (std::uint32_t channel = 0; channel < 3; ++channel) {
        const HeadSpec h = spec_of(channel);
        const std::uint32_t stack = h.cells - 1;
        const auto rises = [&](const char* name, std::uint32_t cell, HeadKnob knob, double hz, double db) {
            const HeadKnob k = amp::channel_knob(knob, channel);
            const double d = gain_db(h, cell, k, 0.9, hz) - gain_db(h, cell, k, 0.1, hz);
            check(d >= db, "channel " + std::to_string(channel + 1) + " " + name + " rise, dB", d);
        };
        // The second cell of every channel stands behind its gain pot.
        rises("gain", 1, HeadKnob::Gain, 1000.0, 6.0);
        rises("volume", stack, HeadKnob::Master, 1000.0, 6.0);
        rises("low", stack, HeadKnob::Bass, 80.0, 3.0);
        rises("mid", stack, HeadKnob::Middle, 600.0, 2.0);
        rises("high", stack, HeadKnob::Treble, 5000.0, 3.0);
    }
}

double preamp_db(std::uint32_t channel, double hz) {
    const HeadSpec h = spec_of(channel);
    double db = 0.0;
    for (std::uint32_t i = 0; i < h.cells; ++i) db += gain_db(h, i, HeadKnob::Depth, 0.5, hz);
    return db;
}

void channels_are_ordered() {
    const double clean = preamp_db(0, 1000.0), crunch = preamp_db(1, 1000.0), lead = preamp_db(2, 1000.0);
    check(crunch > clean + 10.0, "crunch over clean, dB", crunch - clean);
    check(lead > crunch + 6.0, "lead over crunch, dB", lead - crunch);
}

// The plates' difference at `hz` for a sine of `in` volts at the grid and `fb`
// at the feedback tap, after half a second of it.
std::complex<double> inverter_at(double presence, double depth, double hz, double in, double fb) {
    amp::HeadKnobs k;
    k.pos[amp::at(HeadKnob::Presence3)] = presence;
    k.pos[amp::at(HeadKnob::Depth)] = depth;
    const HeadSpec h = spec_of(2);
    dsp::CircuitCell c;
    if (!prepare(c, h.inverter, 0.0, k)) return 0.0;
    const int settle = static_cast<int>(0.5 * kRate);
    const int measure = static_cast<int>(std::round(std::ceil(0.05 * hz) * kRate / hz));
    std::complex<double> sum = 0.0;
    for (int n = 0; n < settle + measure; ++n) {
        const double phase = 2.0 * kPi * hz * n / kRate, x = std::sin(phase);
        double out[2] = {};
        c.solve(in * x, fb * x, out);
        c.commit();
        if (n >= settle) sum += (out[0] - out[1]) * std::polar(1.0, -phase);
    }
    return sum * (2.0 / measure);
}

// More presence or resonance is less feedback in its band, so less of the tap
// reaches the plates; and what reaches them opposes the input.
void presence_and_resonance() {
    const auto drop = [](double hz, double p0, double d0, double p1, double d1) {
        return 20.0 * std::log10(std::abs(inverter_at(p0, d0, hz, 0.0, 0.1)) /
                                 (std::abs(inverter_at(p1, d1, hz, 0.0, 0.1)) + 1e-12));
    };
    const double presence = drop(5000.0, 0.0, 0.0, 1.0, 0.0), depth = drop(80.0, 0.5, 0.0, 0.5, 1.0);
    check(presence >= 3.0, "presence: feedback removed at 5 kHz, dB", presence);
    check(depth >= 3.0, "resonance: feedback removed at 80 Hz, dB", depth);
    const std::complex<double> from_in = inverter_at(0.5, 0.5, 1000.0, 0.1, 0.0),
                               from_fb = inverter_at(0.5, 0.5, 1000.0, 0.0, 0.1);
    const double cosine = std::real(from_in * std::conj(from_fb)) / (std::abs(from_in) * std::abs(from_fb) + 1e-12);
    check(cosine < -0.7, "feedback opposes the input, cosine", cosine);
}

void power_section_is_marked_assumed() {
    const sonora::dsp::PowerStageSpec p = spec_of(2).power;
    const sonora::dsp::Value* values[] = {&p.coupling_f, &p.grid_leak_ohms, &p.bias_v, &p.rail.idle_v,
                                          &p.transformer.primary_h, &p.feedback_tap};
    const long marked = std::count_if(std::begin(values), std::end(values), [](const sonora::dsp::Value* v) {
        return v->origin == sonora::dsp::Origin::Assumed;
    });
    check(marked == 6, "100 W section values marked assumed", static_cast<double>(marked));
    check(p.tubes_per_side == 2, "valves a side", p.tubes_per_side);
}

}  // namespace

int main() {
    operating_points();
    printed_voltages();
    every_drawn_control_is_read();
    knobs_of_the_preamp();
    channels_are_ordered();
    presence_and_resonance();
    power_section_is_marked_assumed();
    return failures == 0 ? 0 : 1;
}
