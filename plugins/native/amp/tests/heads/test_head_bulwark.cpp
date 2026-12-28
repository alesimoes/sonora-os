// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bulwark's parts list (src/heads/bulwark.cpp): what each switch changes,
// that every knob of its panel is a pot that changes the sound, and that each
// cell solves. Every value of this head is ours (note section 8), so nothing
// here is held against a published figure.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "../../src/heads/heads.h"
#include "sonora/dsp/circuit_cell.h"

namespace {

using namespace sonora;
using namespace sonora::native::amp;

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAIL %s\n", what.c_str());
        ++failures;
    }
}

std::vector<const dsp::CircuitSpec*> circuits(const HeadSpec& h) {
    std::vector<const dsp::CircuitSpec*> all;
    for (std::uint32_t i = 0; i < h.cells; ++i) all.push_back(&h.cell[i]);
    all.push_back(&h.inverter);
    return all;
}

// No floating node, no guess passed off as read, room left in the table.
void check_parts(const dsp::CircuitSpec& c, const std::string& where) {
    std::uint32_t ends[dsp::kMaxNodes] = {};
    std::uint32_t parts = 0;
    for (const dsp::Part& p : c.part) {
        if (p.kind == dsp::PartKind::End) break;
        ++parts;
        check(p.value.origin == dsp::Origin::Assumed, where + ": a value not marked assumed");
        std::set<dsp::Node> nodes = {p.a};
        if (p.kind != dsp::PartKind::Supply) nodes.insert(p.b);
        if (p.kind == dsp::PartKind::Pot) nodes.insert(p.w);
        for (dsp::Node n : nodes) ++ends[n];
    }
    for (std::uint32_t t = 0; t < c.triodes; ++t)
        for (dsp::Node n : {c.triode[t].grid, c.triode[t].plate, c.triode[t].cathode}) ++ends[n];
    check(parts < dsp::kMaxParts, where + ": the parts table is full");
    for (std::uint32_t n = dsp::kFirstFree; n < dsp::kMaxNodes; ++n)
        check(ends[n] != 1, where + ": node " + std::to_string(n) + " floats");
}

std::set<std::uint8_t> controls_of(const HeadSpec& h) {
    std::set<std::uint8_t> found;
    for (const dsp::CircuitSpec* c : circuits(h))
        for (const dsp::Part& p : c->part)
            if (p.kind == dsp::PartKind::Pot) found.insert(p.control);
    return found;
}

std::set<std::uint8_t> knobs(std::initializer_list<HeadKnob> list) {
    std::set<std::uint8_t> s;
    for (HeadKnob k : list) s.insert(at(k));
    return s;
}

HeadSpec head(std::uint32_t channel, bool boost = false, bool half = false) {
    HeadSwitches s;
    s.channel = channel;
    s.boost = boost;
    s.half_power = half;
    return bulwark(s);
}

void switches() {
    using K = HeadKnob;
    const std::set<std::uint8_t> want[3] = {
        knobs({K::Gain, K::Bass, K::Middle, K::Treble, K::Master, K::Presence, K::Depth}),
        knobs({K::Gain2, K::Bass2, K::Middle2, K::Treble2, K::Master2, K::Presence, K::Depth}),
        knobs({K::Gain3, K::Bass2, K::Middle2, K::Treble2, K::Master3, K::Presence, K::Depth}),
    };
    for (std::uint32_t ch = 0; ch < 3; ++ch) {
        const std::string where = "channel " + std::to_string(ch);
        for (bool boost : {false, true}) {
            const HeadSpec h = head(ch, boost);
            const std::uint32_t cells = ch == 0 ? 2u : boost ? 5u : 4u;
            check(h.cells == cells, where + ": cells");
            check(controls_of(h) == want[ch], where + ": the knobs it reads");
            for (const dsp::CircuitSpec* c : circuits(h)) check_parts(*c, where + ", " + c->name);
            std::uint32_t valves = 0;
            for (std::uint32_t i = 0; i < h.cells; ++i) valves += h.cell[i].triodes;
            // The stages a channel is made of, the follower apart.
            check(valves == (ch == 0 ? 3u : boost ? 6u : 5u), where + ": valves");
            check(h.inverter.triodes == 2 && h.inverter.outputs == 2, where + ": inverter");
        }
    }
    check(head(7).cells == head(2).cells && controls_of(head(7)) == want[2], "a channel past the last");
    check(head(1).power.tubes_per_side == 2, "full power: four valves");
    check(head(1, false, true).power.tubes_per_side == 1, "half power: two valves");
}

// |H| in dB of every cell, at the given knobs.
bool responses(const HeadSpec& h, const double* pos, std::vector<double>& db) {
    db.clear();
    double rest = 0.0;
    for (std::uint32_t i = 0; i < h.cells; ++i) {
        dsp::CircuitCell cell;
        const char* error = "";
        if (!cell.prepare(h.cell[i], 192000.0, rest, pos, kHeadKnobCount, &error)) {
            check(false, std::string(h.cell[i].name) + ": " + error);
            return false;
        }
        for (double hz : {80.0, 800.0, 6000.0})
            db.push_back(20.0 * std::log10(std::abs(cell.small_signal(hz, 0)) + 1e-12));
        rest = cell.rest_voltage(h.cell[i].output[0]);
    }
    return true;
}

// Presence and depth act through the loop, which needs the power stage: the
// amp suite's run of the whole head measures those.
void every_knob_is_heard() {
    for (std::uint32_t ch = 0; ch < 3; ++ch) {
        const HeadSpec h = head(ch);
        for (std::uint8_t k : controls_of(h)) {
            if (k == at(HeadKnob::Presence) || k == at(HeadKnob::Depth)) continue;
            HeadKnobs low, high;
            low.pos[k] = 0.1;
            high.pos[k] = 0.9;
            std::vector<double> a, b;
            if (!responses(h, low.pos.data(), a) || !responses(h, high.pos.data(), b)) return;
            double most = 0.0;
            for (std::size_t i = 0; i < a.size(); ++i) most = std::max(most, std::abs(a[i] - b[i]));
            check(most > 1.0, "channel " + std::to_string(ch) + ": knob " + std::to_string(k) + " is not heard");
        }
    }
}

// The valve stages amplify, and the inverter's plates move against each other.
void stages() {
    const HeadKnobs noon;
    for (std::uint32_t ch = 1; ch < 3; ++ch) {
        const HeadSpec h = head(ch);
        dsp::CircuitCell first;
        const char* error = "";
        if (!first.prepare(h.cell[0], 192000.0, 0.0, noon.pos.data(), kHeadKnobCount, &error)) {
            check(false, std::string("input stage: ") + error);
            continue;
        }
        const double gain = std::abs(first.small_signal(1000.0, 0));
        check(gain > 20.0 && gain < 100.0, "input stage gain " + std::to_string(gain));
    }
    const HeadSpec h = head(1);
    dsp::CircuitCell pair;
    const char* error = "";
    if (!pair.prepare(h.inverter, 192000.0, 200.0, noon.pos.data(), kHeadKnobCount, &error)) {
        check(false, std::string("inverter: ") + error);
        return;
    }
    const std::complex<double> driven = pair.small_signal(1000.0, 0), other = pair.small_signal(1000.0, 1);
    check(std::abs(driven) > 5.0 && std::abs(other) > 5.0, "inverter gain");
    check((driven * std::conj(other)).real() < 0.0, "inverter plates in phase");
}

}  // namespace

int main() {
    switches();
    stages();
    every_knob_is_heard();
    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
