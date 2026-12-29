// SPDX-License-Identifier: GPL-3.0-or-later
#include "suite_heads.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "heads/loaded_spec.h"
#include "spice_heads/support.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/power_stage.h"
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

// A low power chord at guitar level.
std::vector<float> chord(double seconds) {
    std::vector<float> x(static_cast<std::size_t>(seconds * kFs));
    for (std::size_t n = 0; n < x.size(); ++n) {
        const double t = dsp::kTwoPi * static_cast<double>(n) / kFs;
        x[n] = static_cast<float>(0.2 * (std::sin(82.41 * t) + std::sin(123.47 * t) + std::sin(164.81 * t)));
    }
    return x;
}

// The head as AS Amp plays it: its matched cabinet, with `speaker` in it
// (1 is the catalogue's first; 0 is the matched one).
HeadSpec loaded(std::uint32_t head, const HeadSwitches& sw, std::uint32_t speaker, const char** error,
                const amp::HeadEntry* table) {
    const std::uint32_t voice = amp::kFirstHead + head;
    cabinets::RigChoices choices;
    choices.speaker = speaker;
    return amp::loaded_head(voice, sw, cabinets::rig(voice, choices), error, table);
}

// Every circuit a head has, on every speaker, played with each gain at 10: it
// prepares, stays finite, never restarts or misses the loop, and keeps one
// latency. The loop closes around the speaker's impedance, so a count with one
// speaker says nothing of the others.
void plays_every_position(Suite& s, const std::string& name, std::uint32_t head, const std::vector<Position>& all,
                          const amp::HeadEntry* table) {
    HeadKnobs k;
    for (HeadKnob g : {HeadKnob::Gain, HeadKnob::Gain2, HeadKnob::Gain3, HeadKnob::Master, HeadKnob::Master2,
                       HeadKnob::Master3})
        k.pos[static_cast<std::uint32_t>(g)] = 1.0;
    const std::vector<float> in = chord(measure::quick() ? 0.1 : 1.0);
    std::uint64_t restarts = 0, misses = 0;
    std::uint32_t steps = 0;
    int refused = 0, infinite = 0, apart = 0, strays = 0;
    std::set<std::uint32_t> latencies;
    std::string why;
    for (const Position& p : all) strays += !knobs_in_range(p.spec);
    for (std::uint32_t speaker = 1; speaker <= cabinets::kSpeakerCount; ++speaker)
        for (const Position& p : all) {
            const char* error = "";
            const HeadSpec spec = loaded(head, p.switches, speaker, &error, table);
            if (spec.empty()) {
                ++refused;
                why = error;
                continue;
            }
            for (HeadQuality q : {HeadQuality::Standard, HeadQuality::Eco}) {
                HeadEngine e;
                if (!e.prepare(spec, q, kFs, 2)) {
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
                steps = std::max(steps, e.max_loop_steps());
            }
        }
    s.check(name + ": circuits refused", refused, 0, refused == 0, "", why);
    s.check(name + ": pots that name no knob", strays, 0, strays == 0, "");
    s.check(name + ": samples not finite", infinite, 0, infinite == 0, "");
    s.check(name + ": equal inputs, different outputs", apart, 0, apart == 0, "");
    s.check(name + ": restarts at gain 10", static_cast<double>(restarts), 0, restarts == 0, "");
    s.check(name + ": loop misses at gain 10", static_cast<double>(misses), 0, misses == 0, "");
    s.check(name + ": most loop steps", steps, HeadEngine::kMaxLoopSteps, steps <= HeadEngine::kMaxLoopSteps, "");
    s.check(name + ": latencies across switches", static_cast<double>(latencies.size()), 1, latencies.size() == 1, "");
}

// Silence in, silence out, from rest and after the pots have moved in it: a pot
// that moves a plate's rest must not be heard, nor may the loop's solver leave
// its last bits going round.
void silence_stays_silent(Suite& s, const std::string& name, std::uint32_t head, const std::vector<Position>& all,
                          const amp::HeadEntry* table) {
    HeadKnobs low, high;
    for (HeadKnob g : {HeadKnob::Gain, HeadKnob::Gain2, HeadKnob::Gain3, HeadKnob::Master, HeadKnob::Master2,
                       HeadKnob::Master3}) {
        low.pos[static_cast<std::uint32_t>(g)] = 0.1;
        high.pos[static_cast<std::uint32_t>(g)] = 1.0;
    }
    constexpr std::uint32_t kBlocks = 300;  // of kChunk: 0.1 s
    double peak = 0.0;
    for (const Position& p : all)
        for (HeadQuality q : {HeadQuality::Standard, HeadQuality::Eco}) {
            const char* error = "";
            HeadEngine e;
            if (!e.prepare(loaded(head, p.switches, 0, &error, table), q, kFs, 2))
                return s.fail(name + ": silence: " + e.error());
            e.set_knobs(low, true);
            for (std::uint32_t b = 0; b < kBlocks; ++b) {
                if (b == kBlocks / 3) e.set_knobs(high, false);
                float l[HeadEngine::kChunk] = {}, r[HeadEngine::kChunk] = {};
                float* io[2] = {l, r};
                e.process(io, HeadEngine::kChunk);
                for (std::uint32_t i = 0; i < HeadEngine::kChunk; ++i)
                    peak = std::max({peak, std::fabs(static_cast<double>(l[i])), std::fabs(static_cast<double>(r[i]))});
            }
        }
    const double db = measure::to_db(peak);
    s.check(name + ": silence in, worst sample out", db, -120.0, db <= -120.0, "dBFS");
}

// An amplifier forgets a click; one whose loop oscillates does not: the click
// moves the oscillation's phase, and the two outputs never agree again. Played
// hard and half as hard, for a loop can be stable at rest and not when its
// valves conduct, with the most feedback at the top (presence at 0) and at noon.
void forgets_a_click(Suite& s, const std::string& name, std::uint32_t head, const std::vector<Position>& all,
                     const amp::HeadEntry* table) {
    const std::vector<float> in = chord(measure::quick() ? 0.25 : 0.5);
    double worst = -300.0;
    std::string where;
    for (std::size_t p = 0; p < all.size(); ++p)
        for (HeadQuality q : {HeadQuality::Standard, HeadQuality::Eco}) {
            if (measure::quick() && q == HeadQuality::Eco) continue;
            const char* error = "";
            HeadEngine e;
            if (!e.prepare(loaded(head, all[p].switches, 0, &error, table), q, kFs, 2))
                return s.fail(name + ": click: " + e.error());
            for (double gain : {0.5, 1.0})
                for (double presence : {0.0, 0.5}) {
                    if (measure::quick() && gain != 1.0) continue;
                    HeadKnobs k;
                    for (HeadKnob g : {HeadKnob::Gain, HeadKnob::Gain2, HeadKnob::Gain3, HeadKnob::Master,
                                       HeadKnob::Master2, HeadKnob::Master3})
                        k.pos[static_cast<std::uint32_t>(g)] = gain;
                    for (HeadKnob g : {HeadKnob::Presence, HeadKnob::Presence2, HeadKnob::Presence3})
                        k.pos[static_cast<std::uint32_t>(g)] = presence;
                    std::vector<float> l = in, r = in;
                    for (std::size_t n = 64; n < 80; ++n) r[n] += 1e-3f;
                    play(e, k, l, r);
                    double all_of_it = 0.0, apart = 0.0;
                    for (std::size_t n = l.size() * 3 / 4; n < l.size(); ++n) {
                        const double d = static_cast<double>(l[n]) - r[n];
                        all_of_it += static_cast<double>(l[n]) * l[n];
                        apart += d * d;
                    }
                    const double db = 0.5 * measure::to_db(apart / all_of_it);
                    if (db <= worst) continue;
                    worst = db;
                    where = "position " + std::to_string(p) + (q == HeadQuality::Eco ? ", eco" : ", standard") +
                            ", gain " + std::to_string(gain) + ", presence " + std::to_string(presence);
                }
        }
    s.check(name + ": what is left of a click", worst, -60.0, worst <= -60.0, "dB", where);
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

bool reads_feedback(const dsp::CircuitSpec& c) {
    for (const dsp::Part& p : c.part) {
        if (p.kind == dsp::PartKind::End) break;
        if (p.a == dsp::kFeedback || p.b == dsp::kFeedback) return true;
    }
    return false;
}

// The loop's gain at rest, negative for every head that has one. The head says
// which plate is output 0, the power stage which way the load moves: each can
// be right alone and the pair a positive loop.
void feedback_is_negative(Suite& s, const std::string& name, std::uint32_t head, const std::vector<Position>& all) {
    const HeadKnobs k;
    double worst = -1e9;
    std::uint32_t loops = 0;
    for (const Position& p : all) {
        const char* error = "";
        const HeadSpec h = matched_head(head, p.switches, &error);
        if (h.cells == 0) return s.fail(name + ": feedback: " + error);
        if (h.power.feedback_tap.v == 0.0 || !reads_feedback(h.inverter)) continue;
        double rest = 0.0;
        dsp::CircuitCell cell;
        for (std::uint32_t i = 0; i <= h.cells; ++i) {
            const dsp::CircuitSpec& spec = i < h.cells ? h.cell[i] : h.inverter;
            if (!cell.prepare(spec, 4.0 * kFs, rest, k.pos.data(), amp::kHeadKnobCount, &error))
                return s.fail(name + ": feedback: " + error);
            if (i < h.cells) rest = cell.rest_voltage(spec.output[0]);
        }
        const double a = cell.rest_voltage(h.inverter.output[0]), b = cell.rest_voltage(h.inverter.output[1]);
        dsp::PowerStage power;
        if (!power.prepare(h.power, 4.0 * kFs, a, b, &error)) return s.fail(name + ": feedback: " + error);
        double plate[dsp::kMaxOutputs] = {};
        cell.solve(rest, 0.0, plate);
        power.solve(plate[0], plate[1]);
        worst = std::max(worst, h.power.feedback_tap.v * (power.slope_a() * cell.feedback_slope(0) +
                                                          power.slope_b() * cell.feedback_slope(1)));
        ++loops;
    }
    // Chime and Ember have no loop; any other without one has lost it.
    const bool open = name == "chime" || name == "ember";
    s.check(name + ": circuits with a feedback loop", loops, open ? 0 : 1, open ? loops == 0 : loops > 0, "");
    if (loops > 0) s.check(name + ": loop gain at rest, the least negative", worst, 0.0, worst < 0.0, "");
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

// What AS Amp plays: the same play checks as the circuits'.
void voicings_hold(Suite& s) {
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h) {
        const std::string name = std::string(amp::kHeads[h].name) + " (played)";
        const HeadFacts f = facts_of(h);
        HeadSwitches past = f.switches, last = f.switches;
        past.channel = 2;
        last.channel = f.channels - 1;
        if (f.channels < 3)
            s.check(name + ": a channel past the last is the last",
                    signature(amp::kHeads[h].spec(past)) != signature(amp::kHeads[h].spec(last)), 0,
                    signature(amp::kHeads[h].spec(past)) == signature(amp::kHeads[h].spec(last)), "");
        const std::vector<Position> all = positions(h, f.channels);
        plays_every_position(s, name, h, all, amp::kHeads);
        silence_stays_silent(s, name, h, all, amp::kHeads);
        forgets_a_click(s, name, h, all, amp::kHeads);
    }
}

void heads_hold(Suite& s) {
    voicings_hold(s);
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h) {
        const std::string name = amp::kCircuits[h].name;
        const HeadFacts f = facts_of(h);
        const std::vector<Position> all = positions(h, f.channels, amp::kCircuits);
        const char* error = "";
        const HeadSpec printed = loaded(h, f.switches, 0, &error, amp::kCircuits);
        // Bulwark has no printed circuit; test_head_bulwark*.cpp has its checks.
        if (printed.cascade.on) continue;
        if (printed.empty()) {
            s.fail(name + ": " + error);
            continue;
        }
        HeadSwitches past = f.switches, last = f.switches;
        past.channel = 2;
        last.channel = f.channels - 1;
        if (f.channels < 3)
            s.check(name + ": a channel past the last is the last",
                    signature(amp::kCircuits[h].spec(past)) != signature(amp::kCircuits[h].spec(last)), 0,
                    signature(amp::kCircuits[h].spec(past)) == signature(amp::kCircuits[h].spec(last)), "");
        std::uint32_t assumed = 0;
        for (const Position& p : all) assumed = std::max(assumed, assumed_in(p.spec));
        s.check(name + ": assumed parts, worst switch position", assumed, f.assumed_parts, assumed <= f.assumed_parts,
                "parts");
        plays_every_position(s, name, h, all, amp::kCircuits);
        silence_stays_silent(s, name, h, all, amp::kCircuits);
        forgets_a_click(s, name, h, all, amp::kCircuits);
        const dsp::Value& winding = printed.power.transformer.winding_f;
        s.check(name + ": winding capacitance", winding.v * 1e9, 0.0, winding.v > 0.0, "nF");
        printed_volts(s, name, printed, f);
        feedback_is_negative(s, name, h, all);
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
