// SPDX-License-Identifier: GPL-3.0-or-later
#include "support.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"

namespace sonora::native::suites::amp_heads {

using amp::HeadEngine;
using amp::HeadKnobs;
using amp::HeadSpec;
using amp::HeadSwitches;

namespace {

constexpr double kFs = 48000.0;

// In the order of amp::kHeads.
HeadFacts (*const kFacts[])() = {razor_facts,   brass_facts, crown_head_facts, anvil_facts, chime_facts,
                                 bulwark_facts, forge_facts, ember_facts,      apex_facts};
static_assert(sizeof kFacts / sizeof kFacts[0] == amp::kHeadCount, "a head without facts");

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

}  // namespace

HeadFacts facts_of(std::uint32_t head) { return kFacts[head](); }

std::vector<double> signature(const dsp::CircuitSpec& c) {
    std::vector<double> s;
    sign(s, c);
    return s;
}

std::vector<double> signature(const dsp::PowerStageSpec& p) {
    std::vector<double> s;
    for (double x : {p.device.mu, p.device.ex, p.device.kg1, p.device.kg2, p.device.kp, p.device.kvb,
                     double(p.tubes_per_side)})
        s.push_back(x);
    const dsp::OutputTransformerSpec& t = p.transformer;
    const dsp::SpeakerLoad& l = p.load;
    for (const dsp::Value* v : {&p.coupling_f, &p.grid_leak_ohms, &p.grid_stop_ohms, &p.screen_ohms,
                                &p.grid_current_ohms, &p.bias_v, &p.cathode_ohms, &p.cathode_f, &t.plate_to_plate_ohms,
                                &t.primary_h, &t.leakage_h, &t.winding_ohms, &t.winding_f, &l.nominal_ohms, &l.r_coil, &l.l_coil, &l.l_eddy, &l.r_eddy,
                                &l.resonance_hz, &l.q_mechanical, &l.q_electrical, &p.rail.idle_v,
                                &p.rail.screen_idle_v, &p.rail.source_ohms, &p.rail.reservoir_f, &p.feedback_tap})
        sign(s, *v);
    return s;
}

std::vector<double> signature(const HeadSpec& h) {
    std::vector<double> s{double(h.cells)};
    for (std::uint32_t i = 0; i < h.cells; ++i) sign(s, h.cell[i]);
    sign(s, h.inverter);
    const std::vector<double> power = signature(h.power);
    s.insert(s.end(), power.begin(), power.end());
    // A cascade head has no parts: its switches are these.
    if (h.cascade.on) {
        const amp::CascadeChannel& c = h.cascade.voicing;
        for (std::uint32_t i = 0; i < c.stages; ++i) {
            const amp::StageSpec& t = c.stage[i];
            s.insert(s.end(), {t.supply_v, t.r_plate, t.r_cathode, double(t.bypassed), t.r_source, t.high_pass_hz,
                               t.low_pass_hz, t.divider});
        }
        const dsp::ToneStackCircuit& k = c.stack;
        s.insert(s.end(), {k.r_treble, k.r_bass, k.r_mid, k.r_slope, k.c_treble, k.c_bass, k.c_mid});
        s.insert(s.end(), {double(c.stages), double(c.stack_after), double(c.gain_after), double(c.gain2_after),
                           double(c.jumpered), c.gain_cap_f, c.bright_max, double(c.oversample), c.up_share,
                           c.lift_hz, c.lift_floor, c.snub_hz, c.body_hz, c.scoop_hz, c.presence_hz, c.depth_hz,
                           double(c.knobs.gain2), double(c.knobs.middle), double(c.knobs.treble),
                           double(c.knobs.depth), double(c.knobs.cut), double(c.knobs.bright), c.gain_at_noon, c.drive_at_noon, c.body_db, c.scoop_db,
                           c.presence_step_db, c.depth_step_db, c.output_ohms, c.power.device.mu, c.power.supply_v,
                           c.power.bias_v, c.power.r_plate_to_plate, c.power.sag, double(c.knobs.gain),
                           double(c.knobs.master), double(c.knobs.bass), double(c.knobs.presence)});
    }
    return s;
}

std::vector<Position> positions(std::uint32_t head, std::uint32_t channels, const amp::HeadEntry* table) {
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
            const HeadSpec spec = table[head].spec(s);
            if (seen.insert(signature(spec)).second) out.push_back({s, spec});
        }
    return out;
}

void play(HeadEngine& e, const HeadKnobs& k, std::vector<float>& l, std::vector<float>& r) {
    e.reset();
    e.set_knobs(k, true);
    for (std::size_t pos = 0; pos < l.size(); pos += HeadEngine::kChunk) {
        float* io[2] = {l.data() + pos, r.data() + pos};
        e.process(io, static_cast<std::uint32_t>(std::min<std::size_t>(HeadEngine::kChunk, l.size() - pos)));
    }
}

// A cascade head has no pots to walk: a knob is read when turning it changes
// what HeadEngine plays.
std::vector<std::uint32_t> heard_knobs(const HeadSpec& spec) {
    std::vector<float> in(1024);
    for (std::size_t n = 0; n < in.size(); ++n)
        in[n] = static_cast<float>(0.1 * (static_cast<double>(n * 7919 % 257) / 128.0 - 1.0));
    HeadSpec loaded = spec;
    loaded.power.load.nominal_ohms = dsp::assumed(16);
    std::vector<std::uint32_t> out;
    HeadEngine e;
    if (!e.prepare(loaded, amp::HeadQuality::Eco, kFs, 2)) return out;
    for (std::uint32_t k = 0; k < amp::kHeadKnobCount; ++k) {
        std::vector<float> low = in, high = in, low_r = in, high_r = in;
        HeadKnobs knobs;
        knobs.pos[k] = 0.2;
        play(e, knobs, low, low_r);
        knobs.pos[k] = 0.8;
        play(e, knobs, high, high_r);
        if (low != high) out.push_back(k);
    }
    return out;
}

namespace {

constexpr std::size_t kSineFrames = static_cast<std::size_t>(0.4 * kFs);

// Half the frames counted times the peak.
double sine_sum(HeadEngine& e, const HeadKnobs& k, double hz) {
    std::vector<float> l(kSineFrames);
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
    return std::hypot(re, im);
}

}  // namespace

double small_signal_db(HeadEngine& e, const HeadKnobs& k, double hz) { return measure::to_db(sine_sum(e, k, hz)); }

double small_signal_volts(HeadEngine& e, const HeadKnobs& k, double hz) {
    return sine_sum(e, k, hz) / (static_cast<double>(kSineFrames / 4) * e.level());
}

}  // namespace sonora::native::suites::amp_heads
