// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amplifier as a whole, a channel at a time, switches as the drawing has
// them: the uncut preamp (small signal, and harmonics at three gain settings)
// and the travel of the controls inside the feedback loop.
#include <algorithm>
#include <cmath>

#include "../heads/loaded_spec.h"
#include "bench.h"
#include "model_run.h"
#include "sonora/dsp/math.h"
#include "sonora/measure/spice.h"
#include "sonora/measure/spice_circuit.h"

namespace sonora::native::suites::amp_heads {

namespace {

using amp::HeadKnob;

constexpr double kChainVolts = 1e-6;  // the whole preamp's gain is large
constexpr double kDriveVolts = 0.1, kDriveHz = 1000.0;
constexpr double kSettle = 0.2, kWindow = 0.02, kStep = 2e-6;
constexpr std::size_t kHarmonics = 5;
constexpr double kTravelHz[] = {80, 160, 400, 1000, 3000, 6000};
constexpr std::size_t kTravelPoints = sizeof kTravelHz / sizeof kTravelHz[0];
constexpr HeadKnob kGains[] = {HeadKnob::Gain, HeadKnob::Gain2, HeadKnob::Gain3};

void set(Controls& c, HeadKnob k, double v) { c[amp::at(k)] = v; }

// The cells and the inverter joined, the feedback held at 0 V.
std::string preamp_subcircuit(const amp::HeadSpec& h, const Controls& c) {
    std::vector<dsp::CircuitSpec> cell(h.cell, h.cell + h.cells);
    cell.push_back(h.inverter);
    return measure::chain_subcircuit(cell.data(), static_cast<std::uint32_t>(cell.size()), "pre", c.data(),
                                     amp::kHeadKnobCount);
}

Case chain_case(const std::string& name, const amp::HeadSpec& h) {
    Case k;
    k.name = name;
    k.netlist = [=](const Results&) {
        return title(name + ", uncut preamp") + preamp_subcircuit(h, amp::HeadKnobs{}.pos) +
               "VIN in 0 DC 0 AC 1\nVFB fb 0 DC 0\nX1 in fb out0 out1 pre\n" + options() + ".control\n" +
               ac_commands(kAcHz, kAcPoints, {"out0", "out1"}) + ".endc\n.end\n";
    };
    k.files = ac_files(kAcPoints, 2);
    k.read = [](const std::string& work, Numbers& out, std::string& error) {
        return read_ac(work, kAcPoints, 2, out, error);
    };
    k.compare = [h](const Numbers& ref, Report& r, const std::string& what) {
        Cascade chain;
        std::string error;
        if (ref.size() != 2 * kAcPoints) return r.fail(what + ": the reference has other points");
        if (!chain.prepare(h, h.cells, kRate, amp::HeadKnobs{}.pos, error)) return r.fail(what + ": " + error);
        const Numbers db = small_signal_levels([&](double in, double* out) { chain.step(in, out); }, kRate, 0.0,
                                               kChainVolts, 2);
        for (std::size_t p = 0; p < db.size(); ++p)
            r.check(what + ": response at " + number(kAcHz[p % kAcPoints]) + " Hz", std::fabs(db[p] - ref[p]),
                    kPreampDb);
    };
    return k;
}

// H1 to H5 of each plate, peak volts.
void compare_harmonics(const amp::HeadSpec& h, const Controls& c, const Numbers& ref, Report& r,
                       const std::string& what) {
    if (ref.size() != 2 * kHarmonics) return r.fail(what + ": the reference has other points");
    Cascade chain;
    std::string error;
    if (!chain.prepare(h, h.cells, kHarmonicRate, c, error)) return r.fail(what + ": " + error);
    const auto from = static_cast<std::size_t>(std::llround(kSettle * kHarmonicRate));
    const auto count = static_cast<std::size_t>(std::llround(kWindow * kHarmonicRate));
    std::vector<double> y[2] = {std::vector<double>(from + count), std::vector<double>(from + count)};
    for (std::size_t n = 0; n < from + count; ++n) {
        double out[dsp::kMaxOutputs] = {};
        chain.step(kDriveVolts * std::sin(dsp::kTwoPi * kDriveHz * static_cast<double>(n) / kHarmonicRate), out);
        y[0][n] = out[0];
        y[1][n] = out[1];
    }
    for (std::size_t o = 0; o < 2; ++o) {
        const measure::Harmonics m = measure::sampled_harmonics(y[o], kHarmonicRate, kDriveHz, from, count);
        const double* want = &ref[o * kHarmonics];
        const std::string at = what + ", plate " + std::to_string(o);
        r.check(at + ": H1", std::fabs(level_db(std::abs(m[0])) - level_db(want[0])), kHarmonicDb);
        for (std::size_t k = 1; k < kHarmonics; ++k) {
            const double dbc = level_db(want[k]) - level_db(want[0]);
            if (dbc <= kHarmonicFloorDbc) continue;
            r.check(at + ": H" + std::to_string(k + 1),
                    std::fabs(level_db(std::abs(m[k])) - level_db(std::abs(m[0])) - dbc), kHarmonicDb);
        }
    }
}

Case harmonics_case(const std::string& name, const amp::HeadSpec& h, double gain) {
    Controls c = amp::HeadKnobs{}.pos;
    for (HeadKnob g : kGains) set(c, g, gain);
    Case k;
    k.name = name;
    k.netlist = [=](const Results&) {
        // Saved from two steps before the window, so its first point is in it.
        return title(name + ", uncut preamp driven") + preamp_subcircuit(h, c) + "VIN in 0 SIN(0 " +
               number(kDriveVolts) + " " + number(kDriveHz) + ")\nVFB fb 0 DC 0\nX1 in fb out0 out1 pre\n" +
               options() + ".control\ntran " + number(kStep) + " " + number(kSettle + kWindow) + " " +
               number(kSettle - 2.0 * kStep) + " " + number(kStep) +
               "\nwrdata h0.txt v(out0)\nwrdata h1.txt v(out1)\n.endc\n.end\n";
    };
    k.files = {"h0.txt", "h1.txt"};
    k.read = [](const std::string& work, Numbers& out, std::string& error) {
        for (const char* file : {"/h0.txt", "/h1.txt"}) {
            measure::Harmonics m;
            if (!measure::spice_harmonics(work + file, kDriveHz, kSettle, kSettle + kWindow, m, error)) return false;
            for (std::size_t i = 0; i < kHarmonics; ++i) out.push_back(std::abs(m[i]));
        }
        return true;
    };
    k.compare = [=](const Numbers& ref, Report& r, const std::string& what) {
        compare_harmonics(h, c, ref, r, what);
    };
    return k;
}

// The inverter without its copy of the output stage's grids: they are in the
// netlist themselves.
dsp::CircuitSpec unloaded(const dsp::CircuitSpec& s) {
    dsp::CircuitSpec out = s;
    std::uint32_t parts = 0;
    while (parts < dsp::kMaxParts && out.part[parts].kind != dsp::PartKind::End) ++parts;
    for (std::uint32_t i = parts - std::min(parts, s.load_parts); i < parts; ++i) out.part[i] = dsp::Part{};
    out.load_parts = 0;
    return out;
}

bool reads(const dsp::CircuitSpec& s, HeadKnob knob) {
    for (const dsp::Part& p : s.part) {
        if (p.kind == dsp::PartKind::End) break;
        if (p.kind == dsp::PartKind::Pot && p.control == amp::at(knob)) return true;
    }
    return false;
}

// Gains and masters so low that nothing clips, before the loop or in it: there
// the drive cancels in a ratio of levels. One position for every head will not
// do: at 2 Bulwark's lead channel puts 75 V on the load at 3 kHz, and at 0.5
// Brass is down where the solver's last bits are.
amp::HeadKnobs quiet_knobs(amp::HeadEngine& e, HeadKnob knob) {
    constexpr double kQuietVolts = 10.0;
    amp::HeadKnobs knobs;
    for (double gain : {0.2, 0.1, 0.05}) {
        for (HeadKnob g : {HeadKnob::Gain, HeadKnob::Gain2, HeadKnob::Gain3, HeadKnob::Master, HeadKnob::Master2,
                           HeadKnob::Master3})
            set(knobs.pos, g, gain);
        double most = 0.0;
        for (double end : {0.0, 1.0})
            for (double hz : {80.0, 1000.0, 6000.0}) {
                set(knobs.pos, knob, end);
                most = std::max(most, small_signal_volts(e, knobs, hz));
            }
        if (most <= kQuietVolts) break;
    }
    return knobs;
}

// The level at the load with the knob at 10, over that with it at 0: the
// closed loop, both at once, against the engine.
Case travel_case(const std::string& name, const amp::HeadSpec& h, HeadKnob knob, const std::string& before) {
    const dsp::Node from = h.cell[h.cells - 1].output[0];
    Case k;
    k.name = name;
    k.netlist = [=](const Results& results) {
        const auto it = results.find(before);
        if (it == results.end() || it->second.size() <= from) return std::string();
        Controls low = amp::HeadKnobs{}.pos, high = low;
        set(low, knob, 0.0);
        set(high, knob, 1.0);
        const dsp::CircuitSpec inv = unloaded(h.inverter);
        return title(name + ", closed loop") +
               measure::cell_subcircuit(inv, "inv0", low.data(), amp::kHeadKnobCount) +
               measure::cell_subcircuit(inv, "inv1", high.data(), amp::kHeadKnobCount) +
               measure::power_subcircuit(h.power, "pwr") + "VIN in 0 DC " + number(it->second[from]) +
               " AC 1\nX10 in fb0 a0 b0 inv0\nX20 a0 b0 spk0 fb0 pwr\nX11 in fb1 a1 b1 inv1\n"
               "X21 a1 b1 spk1 fb1 pwr\n" +
               options() + ".control\n" + ac_commands(kTravelHz, kTravelPoints, {"spk0", "spk1"}) + ".endc\n.end\n";
    };
    k.files = ac_files(kTravelPoints, 2);
    k.read = [](const std::string& work, Numbers& out, std::string& error) {
        Numbers db;
        if (!read_ac(work, kTravelPoints, 2, db, error)) return false;
        for (std::size_t i = 0; i < kTravelPoints; ++i) out.push_back(db[kTravelPoints + i] - db[i]);
        return true;
    };
    k.compare = [=](const Numbers& ref, Report& r, const std::string& what) {
        amp::HeadEngine e;
        if (ref.size() != kTravelPoints) return r.fail(what + ": the reference has other points");
        if (!e.prepare(h, amp::HeadQuality::Standard, 48000.0, 2)) return r.fail(what + ": " + e.error());
        amp::HeadKnobs knobs = quiet_knobs(e, knob);
        for (std::size_t i = 0; i < kTravelPoints; ++i) {
            set(knobs.pos, knob, 0.0);
            const double low = small_signal_db(e, knobs, kTravelHz[i]);
            set(knobs.pos, knob, 1.0);
            r.check(what + ": travel at " + number(kTravelHz[i]) + " Hz",
                    std::fabs(small_signal_db(e, knobs, kTravelHz[i]) - low - ref[i]), kTravelDb);
        }
    };
    return k;
}

}  // namespace

void add_amp_cases(std::uint32_t head, HeadCases& out) {
    const HeadFacts facts = facts_of(head);
    for (std::uint32_t ch = 0; ch < facts.channels; ++ch) {
        amp::HeadSwitches s = facts.switches;
        s.channel = ch;
        const std::string stem = "ch" + std::to_string(ch);
        const char* error = "";
        const amp::HeadSpec h = matched_head(head, s, &error);
        if (h.cells == 0 || h.cells > amp::kMaxHeadCells) {
            out.broken.push_back(stem + ": " + error);
            continue;
        }
        out.cases.push_back(chain_case(stem + "-preamp", h));
        for (double gain : {0.3, 0.6, 1.0})
            out.cases.push_back(harmonics_case(stem + "-gain" + std::to_string(std::lround(10.0 * gain)), h, gain));
        const auto before = out.cell_name.find(prefix_key(h, h.cells - 1));
        if (before == out.cell_name.end()) {
            out.broken.push_back(stem + ": the drawing's switches are no position of the front's");
            continue;
        }
        for (HeadKnob knob : {HeadKnob::Presence, HeadKnob::Presence2, HeadKnob::Presence3, HeadKnob::Depth,
                              HeadKnob::Cut})
            if (reads(h.inverter, knob))
                out.cases.push_back(travel_case(
                    stem + "-travel" + std::to_string(static_cast<int>(amp::at(knob))), h, knob, before->second));
    }
}

}  // namespace sonora::native::suites::amp_heads
