// SPDX-License-Identifier: GPL-3.0-or-later
#include "suite_heads.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../src/heads/head_engine.h"
#include "heads/head_facts.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/math.h"
#include "sonora/native/amp.h"

namespace sonora::native::suites::amp_heads {

namespace {

using amp::HeadEngine;
using amp::HeadKnob;
using amp::HeadKnobs;
using amp::HeadQuality;
using amp::HeadSpec;
using amp::HeadSwitches;
using measure::Suite;

constexpr double kFs = 48000.0;

// In the order of amp::kHeads.
HeadFacts (*const kFacts[])() = {razor_facts,   brass_facts, crown_head_facts, anvil_facts, chime_facts,
                                 bulwark_facts, forge_facts, ember_facts,      apex_facts};
static_assert(sizeof kFacts / sizeof kFacts[0] == amp::kHeadCount, "a head without facts");

// Everything a spec says, as numbers: two switch positions that give the same
// ones are one circuit.
void sign(std::vector<double>& s, const dsp::Value& v) {
    s.push_back(v.v);
    s.push_back(static_cast<double>(v.origin));
}
void sign(std::vector<double>& s, const dsp::CircuitSpec& c) {
    for (const dsp::Part& p : c.part) {
        if (p.kind == dsp::PartKind::End) break;
        for (double x : {static_cast<double>(p.kind), double(p.a), double(p.b), double(p.w), double(p.control),
                         static_cast<double>(p.taper)})
            s.push_back(x);
        sign(s, p.value);
    }
    for (std::uint32_t t = 0; t < c.triodes; ++t)
        for (double x : {double(c.triode[t].grid), double(c.triode[t].plate), double(c.triode[t].cathode),
                         c.triode[t].device.mu})
            s.push_back(x);
    for (std::uint32_t k = 0; k < c.outputs; ++k) s.push_back(c.output[k]);
    s.push_back(c.load_parts);
}
std::vector<double> signature(const HeadSpec& h) {
    std::vector<double> s{double(h.cells)};
    for (std::uint32_t i = 0; i < h.cells; ++i) sign(s, h.cell[i]);
    sign(s, h.inverter);
    const dsp::PowerStageSpec& p = h.power;
    for (double x : {p.device.mu, p.device.ex, p.device.kg1, p.device.kg2, p.device.kp, p.device.kvb,
                     double(p.tubes_per_side)})
        s.push_back(x);
    const dsp::OutputTransformerSpec& t = p.transformer;
    const dsp::SpeakerLoad& l = p.load;
    for (const dsp::Value* v : {&p.coupling_f, &p.grid_leak_ohms, &p.grid_stop_ohms, &p.screen_ohms,
                                &p.grid_current_ohms, &p.bias_v, &p.cathode_ohms, &p.cathode_f, &t.plate_to_plate_ohms,
                                &t.primary_h, &t.leakage_h, &t.winding_ohms, &l.nominal_ohms, &l.r_coil, &l.l_coil,
                                &l.resonance_hz, &l.q_mechanical, &l.q_electrical, &p.rail.idle_v,
                                &p.rail.screen_idle_v, &p.rail.source_ohms, &p.rail.reservoir_f, &p.feedback_tap})
        sign(s, *v);
    return s;
}

// Parts marked Assumed. A cell's copy of the next one's network is not
// counted again.
std::uint32_t assumed_in(const dsp::CircuitSpec& c) {
    std::uint32_t parts = 0, n = 0;
    while (parts < dsp::kMaxParts && c.part[parts].kind != dsp::PartKind::End) ++parts;
    for (std::uint32_t i = 0; i + c.load_parts < parts; ++i) n += c.part[i].value.origin == dsp::Origin::Assumed;
    return n;
}
std::uint32_t assumed_in(const HeadSpec& h) {
    std::uint32_t n = assumed_in(h.inverter);
    for (std::uint32_t i = 0; i < h.cells; ++i) n += assumed_in(h.cell[i]);
    return n;
}

bool knobs_in_range(const HeadSpec& h) {
    bool ok = true;
    for (std::uint32_t i = 0; i <= h.cells; ++i)
        for (const dsp::Part& p : (i < h.cells ? h.cell[i] : h.inverter).part) {
            if (p.kind == dsp::PartKind::End) break;
            ok = ok && (p.kind != dsp::PartKind::Pot || p.control < amp::kHeadKnobCount);
        }
    return ok;
}

// Every position of the front's switches, one per different circuit.
struct Position {
    HeadSwitches switches;
    HeadSpec spec;
};
std::vector<Position> positions(std::uint32_t head, std::uint32_t channels) {
    std::vector<Position> out;
    std::set<std::vector<double>> seen;
    for (std::uint32_t c = 0; c < channels; ++c)
        for (std::uint32_t bits = 0; bits < 256; ++bits) {
            HeadSwitches s;
            s.channel = c;
            s.crunch = bits & 1;
            s.cascade = bits & 2;
            s.boost = bits & 4;
            s.notch = bits & 8;
            s.modern = bits & 16;
            s.tube_rectifier = bits & 32;
            s.pentodes = bits & 64;
            s.half_power = bits & 128;
            const HeadSpec spec = amp::kHeads[head].spec(s);
            if (seen.insert(signature(spec)).second) out.push_back({s, spec});
        }
    return out;
}

// Renders x through the engine at these knobs, both channels the same.
void play(HeadEngine& e, const HeadKnobs& k, std::vector<float>& l, std::vector<float>& r) {
    e.reset();
    e.set_knobs(k, true);
    for (std::size_t pos = 0; pos < l.size(); pos += HeadEngine::kChunk) {
        float* io[2] = {l.data() + pos, r.data() + pos};
        e.process(io, static_cast<std::uint32_t>(std::min<std::size_t>(HeadEngine::kChunk, l.size() - pos)));
    }
}

// A low power chord at guitar level.
std::vector<float> chord(double seconds) {
    std::vector<float> x(static_cast<std::size_t>(seconds * kFs));
    for (std::size_t n = 0; n < x.size(); ++n) {
        const double t = dsp::kTwoPi * static_cast<double>(n) / kFs;
        x[n] = static_cast<float>(0.2 * (std::sin(82.41 * t) + std::sin(123.47 * t) + std::sin(164.81 * t)));
    }
    return x;
}

// Every circuit a head has, played with each gain at 10: it prepares, stays
// finite, never restarts or misses the loop, and keeps one latency.
void plays_every_position(Suite& s, const std::string& name, const std::vector<Position>& all) {
    HeadKnobs k;
    for (HeadKnob g : {HeadKnob::Gain, HeadKnob::Gain2, HeadKnob::Gain3, HeadKnob::Master, HeadKnob::Master2,
                       HeadKnob::Master3})
        k.pos[static_cast<std::uint32_t>(g)] = 1.0;
    const std::vector<float> in = chord(measure::quick() ? 0.1 : 1.0);
    std::uint64_t restarts = 0, misses = 0;
    std::uint32_t passes = 0;
    int refused = 0, infinite = 0, apart = 0, strays = 0;
    std::set<std::uint32_t> latencies;
    std::string why;
    for (const Position& p : all) {
        strays += !knobs_in_range(p.spec);
        for (HeadQuality q : {HeadQuality::Standard, HeadQuality::Eco}) {
            HeadEngine e;
            if (!e.prepare(p.spec, q, kFs, 2)) {
                ++refused;
                why = e.error();
                continue;
            }
            if (q == HeadQuality::Standard) latencies.insert(e.latency());
            std::vector<float> l = in, r = in;
            play(e, k, l, r);
            for (float v : l) infinite += !std::isfinite(v);
            apart += std::memcmp(l.data(), r.data(), l.size() * sizeof(float)) != 0;
            restarts += e.restarts();
            misses += e.loop_misses();
            passes = std::max(passes, e.max_loop_passes());
        }
    }
    s.check(name + ": circuits refused", refused, 0, refused == 0, "", why);
    s.check(name + ": pots that name no knob", strays, 0, strays == 0, "");
    s.check(name + ": samples not finite", infinite, 0, infinite == 0, "");
    s.check(name + ": equal inputs, different outputs", apart, 0, apart == 0, "");
    s.check(name + ": restarts at gain 10", static_cast<double>(restarts), 0, restarts == 0, "");
    s.check(name + ": loop misses at gain 10", static_cast<double>(misses), 0, misses == 0, "");
    s.check(name + ": most loop passes", passes, HeadEngine::kMaxLoopPasses, passes <= HeadEngine::kMaxLoopPasses, "");
    s.check(name + ": latencies across switches", static_cast<double>(latencies.size()), 1, latencies.size() == 1, "");
}

// The voltages printed on the drawing against the model's operating point.
// Cell index `cells` is the inverter.
void printed_volts(Suite& s, const std::string& name, const HeadSpec& h, const HeadFacts& f) {
    double rest[amp::kMaxHeadCells + 1][dsp::kMaxNodes] = {};
    bool solved[amp::kMaxHeadCells + 1] = {};
    HeadKnobs k;
    double input = 0.0;
    for (std::uint32_t i = 0; i <= h.cells && i <= amp::kMaxHeadCells; ++i) {
        const dsp::CircuitSpec& spec = i < h.cells ? h.cell[i] : h.inverter;
        dsp::CircuitCell cell;
        const char* error = "";
        solved[i] = cell.prepare(spec, kFs, input, k.pos.data(), amp::kHeadKnobCount, &error);
        if (!solved[i]) {
            s.fail(name + ": " + spec.name + ": " + error);
            return;
        }
        for (std::uint32_t n = 0; n < dsp::kMaxNodes; ++n)
            rest[i][n] = cell.rest_voltage(static_cast<dsp::Node>(n));
        input = rest[i][spec.output[0]];
    }
    for (std::uint32_t v = 0; v < f.voltage_count; ++v) {
        const PrintedVoltage& p = f.voltages[v];
        const std::string what = name + ": volts, cell " + std::to_string(p.cell) + " node " + std::to_string(p.node);
        if (p.cell > h.cells || p.node >= dsp::kMaxNodes || !solved[p.cell]) {
            s.fail(what + ": no such node");
            continue;
        }
        const double off = std::fabs(rest[p.cell][p.node] - p.volts) / std::fabs(p.volts);
        s.check(what, off, p.tolerance, off <= p.tolerance, "share",
                std::to_string(rest[p.cell][p.node]) + " V, printed " + std::to_string(p.volts));
    }
}

// The fundamental's level, in dB, of a sine too small to clip.
double small_signal_db(HeadEngine& e, const HeadKnobs& k, double hz) {
    std::vector<float> l(static_cast<std::size_t>(0.4 * kFs));
    for (std::size_t n = 0; n < l.size(); ++n)
        l[n] = static_cast<float>(3e-4 * std::sin(dsp::kTwoPi * hz * static_cast<double>(n) / kFs));
    std::vector<float> r = l;
    play(e, k, l, r);
    // The last half: the coupling capacitors have settled.
    double re = 0.0, im = 0.0;
    for (std::size_t n = l.size() / 2; n < l.size(); ++n) {
        const double t = dsp::kTwoPi * hz * static_cast<double>(n) / kFs;
        re += l[n] * std::cos(t);
        im += l[n] * std::sin(t);
    }
    return measure::to_db(std::hypot(re, im));
}

void stated_ranges(Suite& s, const std::string& name, const HeadSpec& h, const HeadFacts& f) {
    if (f.range_count == 0) return;
    HeadEngine e;
    if (!e.prepare(h, HeadQuality::Standard, kFs, 2)) {
        s.fail(name + ": stated ranges: " + e.error());
        return;
    }
    for (std::uint32_t i = 0; i < f.range_count; ++i) {
        const StatedRange& r = f.ranges[i];
        HeadKnobs k;
        k.pos[static_cast<std::uint32_t>(r.knob)] = 0.0;
        const double low = small_signal_db(e, k, r.hz);
        k.pos[static_cast<std::uint32_t>(r.knob)] = 1.0;
        const double db = small_signal_db(e, k, r.hz) - low;
        s.check(name + ": knob " + std::to_string(static_cast<int>(r.knob)) + " travel at " +
                    std::to_string(static_cast<int>(r.hz)) + " Hz",
                db, r.db, std::fabs(db - r.db) <= r.tolerance_db, "dB");
    }
}

}  // namespace

void heads_hold(Suite& s) {
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h) {
        const std::string name = amp::kHeads[h].name;
        const HeadFacts f = kFacts[h]();
        HeadSwitches past = f.switches, last = f.switches;
        past.channel = 2;
        last.channel = f.channels - 1;
        if (f.channels < 3)
            s.check(name + ": a channel past the last is the last",
                    signature(amp::kHeads[h].spec(past)) != signature(amp::kHeads[h].spec(last)), 0,
                    signature(amp::kHeads[h].spec(past)) == signature(amp::kHeads[h].spec(last)), "");
        const std::vector<Position> all = positions(h, f.channels);
        const HeadSpec printed = amp::kHeads[h].spec(f.switches);
        if (printed.cells == 0) {
            s.fail(name + ": not written");
            continue;
        }
        std::uint32_t assumed = 0;
        for (const Position& p : all) assumed = std::max(assumed, assumed_in(p.spec));
        s.check(name + ": assumed parts, worst switch position", assumed, f.assumed_parts, assumed <= f.assumed_parts,
                "parts");
        plays_every_position(s, name, all);
        printed_volts(s, name, printed, f);
        stated_ranges(s, name, printed, f);
    }
}

void table_only_grew(measure::Suite& s) {
    struct Was {
        const char* id;
        float min, max, def;
    };
    static const Was kWas[] = {
        {"bypass", 0, 1, 0},    {"input", -24, 24, 0}, {"output", -24, 12, 0}, {"mix", 0, 100, 100},
        {"normalise", 0, 1, 1}, {"voice", 0, 4, 0},    {"gain", 0, 10, 5},     {"bass", 0, 10, 5},
        {"middle", 0, 10, 5},   {"treble", 0, 10, 5},  {"presence", 0, 10, 5}, {"depth", 0, 10, 5},
        {"master", 0, 10, 5},   {"sag", 0, 100, 30},   {"bright", 0, 1, 0},    {"tight", 20, 300, 20},
        {"gate", -80, -20, -80}};
    static const char* const kWereVoices[] = {"capture", "glass", "tweed", "crown", "molten"};
    const std::unique_ptr<Amp> p = make_amp_plugin();
    const Descriptor& d = p->descriptor();
    int moved = 0;
    for (std::uint32_t i = 0; i < sizeof kWas / sizeof kWas[0]; ++i) {
        const ParamInfo& now = d.params[i];
        const bool longer = std::strcmp(now.id, "voice") == 0;  // choices were appended
        moved += std::strcmp(now.id, kWas[i].id) != 0 || now.min != kWas[i].min || now.def != kWas[i].def ||
                 (longer ? now.max < kWas[i].max : now.max != kWas[i].max);
    }
    for (std::uint32_t i = 0; i < 5; ++i) moved += std::strcmp(d.params[amp::kVoice].choices[i], kWereVoices[i]) != 0;
    s.check("parameters from before the heads that moved", moved, 0.0, moved == 0, "");
    int strays = 0;
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h)
        strays += std::strcmp(d.params[amp::kVoice].choices[amp::kFirstHead + h], amp::kHeads[h].name) != 0;
    s.check("heads whose choice is another's name", strays, 0.0, strays == 0, "");
}

}  // namespace sonora::native::suites::amp_heads
