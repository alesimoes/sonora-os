// SPDX-License-Identifier: GPL-3.0-or-later
//
// Each cell as it is played (operating point and small signal, every switch
// position, the pots at noon and near both ends), and the supply at rest.
#include <algorithm>
#include <cmath>
#include <set>

#include "../heads/loaded_spec.h"
#include "bench.h"
#include "model_run.h"
#include "sonora/measure/spice_circuit.h"

namespace sonora::native::suites::amp_heads {

namespace {

constexpr double kCellVolts = 1e-3;  // of each tone at a cell's input

std::string node_name(const dsp::CircuitSpec& s, std::uint32_t n) {
    for (std::uint32_t k = 0; k < s.outputs; ++k)
        if (s.output[k] == n) return "out" + std::to_string(k);
    if (n == dsp::kInput) return "in";
    if (n == dsp::kFeedback) return "fb";
    return "x1.n" + std::to_string(n);
}

std::vector<std::uint32_t> used_nodes(const dsp::CircuitSpec& s) {
    std::set<std::uint32_t> used;
    for (const dsp::Part& p : s.part) {
        if (p.kind == dsp::PartKind::End) break;
        used.insert(p.a);
        if (p.kind != dsp::PartKind::Supply) used.insert(p.b);
        if (p.kind == dsp::PartKind::Pot) used.insert(p.w);
    }
    for (std::uint32_t t = 0; t < s.triodes; ++t)
        used.insert({s.triode[t].grid, s.triode[t].plate, s.triode[t].cathode});
    used.erase(dsp::kGround);
    return {used.begin(), used.end()};
}

// The pots of this cell turned to `position`; Bright is a switch and stays.
bool turn_pots(const dsp::CircuitSpec& s, double position, Controls& c) {
    bool any = false;
    for (const dsp::Part& p : s.part) {
        if (p.kind == dsp::PartKind::End) break;
        if (p.kind != dsp::PartKind::Pot || p.control >= amp::kHeadKnobCount ||
            p.control == amp::at(amp::HeadKnob::Bright))
            continue;
        c[p.control] = position;
        any = true;
    }
    return any;
}

std::string cell_netlist(const std::string& name, const dsp::CircuitSpec& s, const Controls& c, double input_v) {
    std::vector<std::string> outputs;
    std::string ports;
    for (std::uint32_t k = 0; k < s.outputs; ++k) outputs.push_back("out" + std::to_string(k));
    for (const std::string& o : outputs) ports += " " + o;
    std::string vectors;
    for (std::uint32_t n : used_nodes(s)) vectors += " v(" + node_name(s, n) + ")";
    return title(name + ", " + s.name) + measure::cell_subcircuit(s, "cell", c.data(), amp::kHeadKnobCount) +
           "VIN in 0 DC " + number(input_v) + " AC 1\nVFB fb 0 DC 0\nX1 in fb" + ports + " cell\n" + options() +
           ".control\nop\nwrdata op.txt" + vectors + "\n" + ac_commands(kAcHz, kAcPoints, outputs) +
           ".endc\n.end\n";
}

// The model against one cell's answer: kMaxNodes volts, then the levels.
void compare_cell(const amp::HeadSpec& h, std::uint32_t i, const Controls& c, const Controls& noon,
                  const Numbers& ref, Report& r, const std::string& what) {
    const dsp::CircuitSpec& s = cell_of(h, i);
    if (ref.size() != dsp::kMaxNodes + s.outputs * kAcPoints) return r.fail(what + ": the reference has other points");
    std::string error;
    double input = 0.0;
    if (i > 0) {
        Cascade before;
        if (!before.prepare(h, i - 1, kRate, noon, error)) return r.fail(what + ": " + error);
        input = before.cell(i - 1).rest_voltage(cell_of(h, i - 1).output[0]);
    }
    for (double fs : {kRate, kEcoRate}) {
        dsp::CircuitCell cell;
        const char* why = "";
        if (!cell.prepare(s, fs, input, c.data(), amp::kHeadKnobCount, &why)) return r.fail(what + ": " + why);
        const bool eco = fs == kEcoRate;
        if (!eco) {
            for (std::uint32_t n : used_nodes(s)) {
                const double off = std::fabs(cell.rest_voltage(static_cast<dsp::Node>(n)) - ref[n]);
                r.check(what + ": volts at node " + std::to_string(n), off,
                        std::fmax(kOpShare * std::fabs(ref[n]), kOpFloorV));
            }
            if (s.triodes == 0)
                for (std::uint32_t o = 0; o < s.outputs; ++o)
                    for (std::size_t k = 0; k < kAcPoints; ++k)
                        r.check(what + ": analytic response at " + number(kAcHz[k]) + " Hz",
                                std::fabs(level_db(std::abs(cell.small_signal(kAcHz[k], o))) -
                                          ref[dsp::kMaxNodes + o * kAcPoints + k]),
                                kStackDb);
        }
        const Numbers db = small_signal_levels(
            [&](double in, double* out) {
                cell.solve(in, 0.0, out);
                cell.commit();
            },
            fs, input, kCellVolts, s.outputs);
        const double bar = eco ? kCellEcoDb : s.triodes == 0 ? kStackDb : kCellDb;
        for (std::size_t p = 0; p < db.size(); ++p)
            r.check(what + ": " + (eco ? "eco " : "") + "response at " + number(kAcHz[p % kAcPoints]) + " Hz",
                    std::fabs(db[p] - ref[dsp::kMaxNodes + p]), bar);
    }
}

Case cell_case(const std::string& name, const amp::HeadSpec& h, std::uint32_t i, const Controls& c,
               const Controls& noon, const std::string& before) {
    const dsp::CircuitSpec s = cell_of(h, i);
    const dsp::Node from = i > 0 ? cell_of(h, i - 1).output[0] : dsp::kGround;
    Case k;
    k.name = name;
    k.netlist = [=](const Results& results) {
        double input = 0.0;
        if (i > 0) {
            const auto it = results.find(before);
            if (it == results.end() || it->second.size() <= from) return std::string();
            input = it->second[from];
        }
        return cell_netlist(name, s, c, input);
    };
    k.files = ac_files(kAcPoints, s.outputs);
    k.files.push_back("op.txt");
    k.read = [s](const std::string& work, Numbers& out, std::string& error) {
        const std::vector<std::uint32_t> nodes = used_nodes(s);
        Numbers volts;
        if (!read_op(work + "/op.txt", nodes.size(), volts, error)) return false;
        out.assign(dsp::kMaxNodes, 0.0);
        for (std::size_t j = 0; j < nodes.size(); ++j) out[nodes[j]] = volts[j];
        return read_ac(work, kAcPoints, s.outputs, out, error);
    };
    k.compare = [=](const Numbers& ref, Report& r, const std::string& what) {
        compare_cell(h, i, c, noon, ref, r, what);
    };
    return k;
}

// The supply's voltage at rest, the inverter's plates as they stand.
Case power_case(const std::string& name, const amp::HeadSpec& h, const std::string& inverter) {
    const dsp::Node a = h.inverter.output[0], b = h.inverter.output[1];
    Case k;
    k.name = name;
    k.netlist = [=](const Results& results) {
        const auto it = results.find(inverter);
        if (it == results.end() || it->second.size() <= std::max(a, b)) return std::string();
        return title(name + ", output stage at rest") + measure::power_subcircuit(h.power, "pwr") + "VA ina 0 DC " +
               number(it->second[a]) + "\nVB inb 0 DC " + number(it->second[b]) + "\nX1 ina inb spk fb pwr\n" +
               options() + ".control\nop\nwrdata op.txt v(x1.rail)\n.endc\n.end\n";
    };
    k.files = {"op.txt"};
    k.read = [](const std::string& work, Numbers& out, std::string& error) {
        return read_op(work + "/op.txt", 1, out, error);
    };
    k.compare = [h](const Numbers& ref, Report& r, const std::string& what) {
        Cascade chain;
        std::string error;
        if (ref.size() != 1 || !chain.prepare(h, h.cells, kRate, amp::HeadKnobs{}.pos, error))
            return r.fail(what + ": " + error);
        const dsp::CircuitCell& inv = chain.cell(h.cells);
        dsp::PowerStage power;
        const char* why = "";
        if (!power.prepare(h.power, kRate, inv.rest_voltage(h.inverter.output[0]),
                           inv.rest_voltage(h.inverter.output[1]), &why))
            return r.fail(what + ": " + why);
        r.check(what + ": rail volts", std::fabs(power.rail_voltage() - ref[0]), kOpShare * std::fabs(ref[0]));
    };
    return k;
}

}  // namespace

const dsp::CircuitSpec& cell_of(const amp::HeadSpec& h, std::uint32_t i) {
    return i < h.cells ? h.cell[i] : h.inverter;
}

std::vector<double> prefix_key(const amp::HeadSpec& h, std::uint32_t last) {
    std::vector<double> key;
    for (std::uint32_t i = 0; i <= last; ++i) {
        const std::vector<double> s = signature(cell_of(h, i));
        key.push_back(static_cast<double>(s.size()));
        key.insert(key.end(), s.begin(), s.end());
    }
    return key;
}

std::string head_dir(std::uint32_t head) {
    std::string s = amp::kHeads[head].name;
    for (char& c : s)
        if (c == ' ') c = '_';
    return s;
}

HeadCases head_cases(std::uint32_t head) {
    HeadCases out;
    const std::vector<Position> all = positions(head, facts_of(head).channels, amp::kCircuits);
    std::set<std::vector<double>> supplies;
    for (std::size_t p = 0; p < all.size(); ++p) {
        const char* error = "not written";
        const amp::HeadSpec h = matched_head(head, all[p].switches, &error);
        if (h.cells == 0 || h.cells > amp::kMaxHeadCells) {
            out.broken.push_back(error);
            continue;
        }
        const Controls noon = amp::HeadKnobs{}.pos;
        for (std::uint32_t i = 0; i <= h.cells; ++i) {
            const std::vector<double> key = prefix_key(h, i);
            if (out.cell_name.count(key)) continue;
            const std::string stem = "p" + std::to_string(p) + "-c" + std::to_string(i);
            const std::string before = i > 0 ? out.cell_name.at(prefix_key(h, i - 1)) : std::string();
            out.cell_name[key] = stem + "-noon";
            out.cases.push_back(cell_case(stem + "-noon", h, i, noon, noon, before));
            for (const auto& end : {std::make_pair("-low", 0.15), std::make_pair("-high", 0.85)}) {
                Controls c = noon;
                if (turn_pots(cell_of(h, i), end.second, c))
                    out.cases.push_back(cell_case(stem + end.first, h, i, c, noon, before));
            }
        }
        std::vector<double> supply = signature(h.power);
        const std::string& inverter = out.cell_name.at(prefix_key(h, h.cells));
        const std::vector<double> inv = prefix_key(h, h.cells);
        supply.insert(supply.end(), inv.begin(), inv.end());
        if (supplies.insert(supply).second)
            out.cases.push_back(power_case("p" + std::to_string(p) + "-supply", h, inverter));
    }
    add_amp_cases(head, out);
    return out;
}

}  // namespace sonora::native::suites::amp_heads
