// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0417 section 6: the parts list, written for ngspice. The laws are the
// published ones, as spice.cpp writes them: Dempwolf and Zolzer (DAFx-11,
// eqs. 10-12) for the triodes, Koren (Glass Audio 8(5), 1996) for the power
// valves. ngspice does the solving; nothing here calls the model's solver but
// to read a pot's taper.
#include "sonora/measure/spice_circuit.h"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "sonora/dsp/math.h"
#include "sonora/dsp/tone_stack.h"
#include "spice_util.h"

namespace sonora::measure {

namespace {

using spice_util::sp;

// ngspice refuses a 0 ohm resistor. A pot's section at its end has the 1 ohm
// CircuitCell gives it.
constexpr double kMinOhms = 1e-3;
constexpr double kMinPotOhms = 1.0;

std::string ohms(double r) { return sp(std::max(r, kMinOhms)); }
std::string pot_ohms(double r) { return sp(std::max(r, kMinPotOhms)); }

// A softplus that cannot overflow, the form the model evaluates.
std::string softplus(const std::string& x) { return "(max(" + x + ",0)+ln(1+exp(-abs(" + x + "))))"; }

// The share of a pot between its wiper and its end b.
double wiper_share(dsp::PotTaper taper, double position) {
    switch (taper) {
        case dsp::PotTaper::Log: return dsp::tone_stack_log_taper(position);
        case dsp::PotTaper::ReverseLog: return 1.0 - dsp::tone_stack_log_taper(1.0 - position);
        case dsp::PotTaper::Linear: break;
    }
    return position;
}

// A node with no chain of resistors or pots to ground, the input, the feedback
// or a supply has no operating point: CircuitCell refuses it, though ngspice
// might still answer.
bool has_floating_node(const dsp::CircuitSpec& spec) {
    bool used[dsp::kMaxNodes] = {}, reached[dsp::kMaxNodes] = {};
    for (std::uint32_t n = 0; n < dsp::kFirstFree; ++n) reached[n] = true;
    for (const dsp::Part& p : spec.part) {
        if (p.kind == dsp::PartKind::End) break;
        used[p.a] = true;
        if (p.kind == dsp::PartKind::Supply) reached[p.a] = true;
        else used[p.b] = true;
        if (p.kind == dsp::PartKind::Pot) used[p.w] = true;
    }
    for (std::uint32_t t = 0; t < spec.triodes && t < dsp::kMaxTriodes; ++t)
        used[spec.triode[t].grid] = used[spec.triode[t].plate] = used[spec.triode[t].cathode] = true;
    const auto join = [&](dsp::Node a, dsp::Node b) {
        if (reached[a] || reached[b]) reached[a] = reached[b] = true;
    };
    for (std::uint32_t pass = 0; pass < dsp::kMaxNodes; ++pass)
        for (const dsp::Part& p : spec.part) {
            if (p.kind == dsp::PartKind::End) break;
            if (p.kind == dsp::PartKind::Resistor) join(p.a, p.b);
            if (p.kind == dsp::PartKind::Pot) {
                join(p.a, p.w);
                join(p.w, p.b);
            }
        }
    for (std::uint32_t n = dsp::kFirstFree; n < dsp::kMaxNodes; ++n)
        if (used[n] && !reached[n]) return true;
    return false;
}

// Netlist node of each of a spec's nodes.
struct Names {
    std::string node[dsp::kMaxNodes];
    Names(const std::string& prefix, const std::string& input) {
        for (std::uint32_t n = 0; n < dsp::kMaxNodes; ++n) node[n] = prefix + "n" + std::to_string(n);
        node[dsp::kGround] = "0";
        node[dsp::kInput] = input;
        node[dsp::kFeedback] = "fb";
    }
};

// The parts and valves of one cell, the last `dropped` parts left out. A list
// that cannot be written says so with a line ngspice stops at.
void emit_cell(std::ostream& out, const dsp::CircuitSpec& spec, const Names& names, const std::string& tag,
               std::uint32_t dropped, const double* controls, std::uint32_t control_count) {
    if (has_floating_node(spec)) out << "XUNWRITABLE_floating_node_" << tag << "\n";
    std::uint32_t parts = 0;
    while (parts < dsp::kMaxParts && spec.part[parts].kind != dsp::PartKind::End) ++parts;
    parts -= std::min(parts, dropped);
    for (std::uint32_t i = 0; i < parts; ++i) {
        const dsp::Part& p = spec.part[i];
        const std::string id = tag + std::to_string(i);
        const std::string &a = names.node[p.a], &b = names.node[p.b];
        switch (p.kind) {
            case dsp::PartKind::Resistor: out << "R" << id << " " << a << " " << b << " " << ohms(p.value.v) << "\n"; break;
            case dsp::PartKind::Capacitor: out << "C" << id << " " << a << " " << b << " " << sp(p.value.v) << "\n"; break;
            case dsp::PartKind::Supply: out << "V" << id << " " << a << " 0 DC " << sp(p.value.v) << "\n"; break;
            case dsp::PartKind::Pot: {
                if (p.control >= control_count) {
                    out << "XUNWRITABLE_pot_" << id << "\n";
                    break;
                }
                const double share = wiper_share(p.taper, controls[p.control]);
                const std::string& w = names.node[p.w];
                if (a != w) out << "R" << id << "a " << a << " " << w << " " << pot_ohms((1.0 - share) * p.value.v) << "\n";
                if (w != b) out << "R" << id << "b " << w << " " << b << " " << pot_ohms(share * p.value.v) << "\n";
                break;
            }
            case dsp::PartKind::End: break;
        }
    }
    for (std::uint32_t t = 0; t < spec.triodes && t < dsp::kMaxTriodes; ++t) {
        const dsp::TriodeAt& v = spec.triode[t];
        const dsp::TriodeDevice& d = v.device;
        const std::string &g = names.node[v.grid], &p = names.node[v.plate], &k = names.node[v.cathode];
        const std::string id = tag + "t" + std::to_string(t);
        const std::string vgk = "v(" + g + "," + k + ")";
        const std::string ig = sp(d.gg) + "*pow(" + softplus(sp(d.cg) + "*" + vgk) + "/" + sp(d.cg) + "," + sp(d.xi) +
                               ")+" + sp(d.ig0);
        const std::string u = sp(d.c) + "*(v(" + p + "," + k + ")/" + sp(d.mu) + "+" + vgk + ")";
        out << "BP" << id << " " << p << " " << k << " I=" << sp(d.g) << "*pow(" << softplus(u) << "/" << sp(d.c) << ","
            << sp(d.gamma) << ")-(" << ig << ")\n"
            << "BG" << id << " " << g << " " << k << " I=" << ig << "\n"
            << "CGP" << id << " " << g << " " << p << " " << sp(d.c_gp) << "\n";
    }
}

std::string ports(std::uint32_t outputs) {
    std::string s = "in fb";
    for (std::uint32_t k = 0; k < outputs; ++k) s += " out" + std::to_string(k);
    return s;
}

// Gives the outputs their port names; a node listed twice is tied across.
void name_outputs(std::ostream& out, const dsp::CircuitSpec& spec, Names& names) {
    for (std::uint32_t k = 0; k < spec.outputs && k < dsp::kMaxOutputs; ++k) {
        const std::string port = "out" + std::to_string(k);
        std::string& node = names.node[spec.output[k]];
        if (node.compare(0, 3, "out") == 0) out << "Vtie" << k << " " << port << " " << node << " DC 0\n";
        else node = port;
    }
}

// The idle currents of one side of the output stage, all its valves.
struct Idle {
    double plate = 0.0, screen = 0.0;
};
Idle idle_side(const dsp::PowerStageSpec& s, double cathode_v) {
    const double n = s.tubes_per_side;
    Idle i;
    // The screen's drop and the winding's feed back on the currents, weakly:
    // a damped fixed point settles.
    for (int pass = 0; pass < 200; ++pass) {
        const double vg2 = s.rail.screen_idle_v.v - cathode_v - i.screen * s.screen_ohms.v / n;
        const double vp = s.rail.idle_v.v - cathode_v - i.plate * 0.5 * s.transformer.winding_ohms.v;
        const dsp::PentodeCurrents c = dsp::pentode_currents(s.device, s.bias_v.v - cathode_v, vg2, vp);
        i.plate += 0.3 * (n * c.ip - i.plate);
        i.screen += 0.3 * (n * c.ig2 - i.screen);
    }
    return i;
}

// The current the whole stage draws at rest, the shared cathode solved.
double idle_current(const dsp::PowerStageSpec& s) {
    const auto total = [&](double vk) {
        const Idle i = idle_side(s, vk);
        return 2.0 * (i.plate + i.screen);
    };
    if (s.cathode_ohms.v <= 0.0) return total(0.0);
    double lo = 0.0, hi = s.rail.screen_idle_v.v;
    for (int pass = 0; pass < 60; ++pass) {
        const double mid = 0.5 * (lo + hi);
        (mid < s.cathode_ohms.v * total(mid) ? lo : hi) = mid;
    }
    return total(lo);
}

}  // namespace

std::string cell_subcircuit(const dsp::CircuitSpec& spec, const std::string& name, const double* controls,
                            std::uint32_t control_count) {
    std::ostringstream out;
    out << ".subckt " << name << " " << ports(spec.outputs) << "\n";
    Names names("", "in");
    name_outputs(out, spec, names);
    emit_cell(out, spec, names, "", 0, controls, control_count);
    out << ".ends " << name << "\n";
    return out.str();
}

std::string chain_subcircuit(const dsp::CircuitSpec* cell, std::uint32_t cells, const std::string& name,
                             const double* controls, std::uint32_t control_count) {
    std::ostringstream out;
    out << ".subckt " << name << " " << ports(cells > 0 ? cell[cells - 1].outputs : 0) << "\n";
    std::string input = "in";
    for (std::uint32_t c = 0; c < cells; ++c) {
        const std::string tag = "c" + std::to_string(c) + "_";
        const bool last = c + 1 == cells;
        Names names(tag, input);
        if (last) name_outputs(out, cell[c], names);
        // The last cell's copied load stands for what is not in this netlist,
        // so it stays; every other copy is the next cell, which is here.
        emit_cell(out, cell[c], names, tag, last ? 0 : cell[c].load_parts, controls, control_count);
        input = names.node[cell[c].output[0]];
    }
    out << ".ends " << name << "\n";
    return out.str();
}

std::string power_subcircuit(const dsp::PowerStageSpec& s, const std::string& name) {
    const dsp::OutputTransformerSpec& tx = s.transformer;
    const dsp::SpeakerLoad& spk = s.load;
    const dsp::PentodeDevice& d = s.device;
    const double n = s.tubes_per_side;
    // The whole primary to the secondary.
    const double turns = std::sqrt(tx.plate_to_plate_ohms.v / spk.nominal_ohms.v);
    const std::string half = sp(0.5 * turns);
    const double open_v = s.rail.idle_v.v + s.rail.source_ohms.v * idle_current(s);
    const bool cathode_bias = s.cathode_ohms.v > 0.0;
    const std::string k = cathode_bias ? "k" : "0";

    std::ostringstream out;
    // "ina", "inb": the inverter's plates; "out0": the load; "fb": the tap.
    out << ".subckt " << name << " ina inb out0 fb\n"
        << "VOC oc 0 DC " << sp(open_v) << "\n"
        << "RSOURCE oc rail " << ohms(s.rail.source_ohms.v) << "\n"
        << "CRES rail 0 " << sp(s.rail.reservoir_f.v) << "\n"
        // The screens' supply follows the rail in its idle proportion.
        << "BSCREEN screen 0 V=v(rail)*" << sp(s.rail.screen_idle_v.v / s.rail.idle_v.v) << "\n";
    if (cathode_bias) {
        out << "RK k 0 " << sp(s.cathode_ohms.v) << "\n"
            << "CK k 0 " << sp(s.cathode_f.v) << "\n";
    }
    out << "VBIAS bias 0 DC " << sp(s.bias_v.v) << "\n";

    // Each side: n equal valves in parallel, so their own resistors are n in
    // parallel too. The grid leak is the side's.
    const std::string x = sp(d.kp) + "*(1/" + sp(d.mu) + "+v(G,K)/max(v(S,K),1e-3))";
    for (const char* side : {"a", "b"}) {
        const std::string z = side;
        const std::string g = "g" + z, g2 = "s" + z, p = "p" + z;
        const std::string gk = "v(" + g + "," + k + ")", sk = "v(" + g2 + "," + k + ")", pk = "v(" + p + "," + k + ")";
        std::string drive = x;
        drive.replace(drive.find("v(G,K)"), 6, gk);
        drive.replace(drive.find("v(S,K)"), 6, sk);
        const std::string e1 = "(" + sk + "/" + sp(d.kp) + "*" + softplus(drive) + ")";
        out << "CC" << z << " in" << z << " x" << z << " " << sp(s.coupling_f.v) << "\n"
            << "RLEAK" << z << " x" << z << " bias " << sp(s.grid_leak_ohms.v) << "\n"
            << "RSTOP" << z << " x" << z << " " << g << " " << ohms(s.grid_stop_ohms.v / n) << "\n"
            << "VSS" << z << " screen m" << z << " DC 0\n"
            << "BSLOAD" << z << " rail 0 I=i(VSS" << z << ")\n"
            << "RSCREEN" << z << " m" << z << " " << g2 << " " << ohms(s.screen_ohms.v / n) << "\n"
            << "BG1" << z << " " << g << " " << k << " I=" << sp(n) << "*max(" << gk << ",0)/" << sp(s.grid_current_ohms.v)
            << "\n"
            << "BG2" << z << " " << g2 << " " << k << " I=" << sp(n) << "*pow(max(" << gk << "+" << sk << "/" << sp(d.mu)
            << ",0),1.5)/" << sp(d.kg2) << "\n"
            << "BP" << z << " " << p << " " << k << " I=(" << sk << ">0)?((" << pk << ">0)?(" << sp(n) << "*2*pow(" << e1
            << "," << sp(d.ex) << ")/" << sp(d.kg1) << "*atan(" << pk << "/" << sp(d.kvb) << ")):0):0\n";
    }

    // The transformer as an ideal centre-tapped one (E sources, and the
    // ampere-turns returned to the secondary) with its magnetising inductance,
    // leakage, winding capacitance and winding resistance beside it. Out follows plate a - plate b.
    out << "EA wa rail vm 0 " << half << "\n"
        << "EB wb rail vm 0 -" << half << "\n"
        << "VPA wa ra DC 0\n"
        << "VPB wb rb DC 0\n"
        << "RWA ra pa " << ohms(0.5 * tx.winding_ohms.v) << "\n"
        << "RWB rb pb " << ohms(0.5 * tx.winding_ohms.v) << "\n"
        << "BSEC 0 vm I=" << half << "*(i(VPB)-i(VPA))\n"
        << "LPRI vm 0 " << sp(tx.primary_h.v / (turns * turns)) << "\n"
        << "LLEAK vm out0 " << sp(tx.leakage_h.v / (turns * turns)) << "\n";
    if (tx.winding_f.v > 0.0) out << "CWIND vm 0 " << sp(tx.winding_f.v * turns * turns) << "\n";

    // The loudspeaker's electrical equivalent (R. H. Small, "Direct-radiator
    // loudspeaker system analysis", JAES 20, 1972): coil, then the mechanical
    // resonance as a parallel RLC. SpeakerLoad's eddy branch, a second
    // inductance with a resistance across it, sits between the two.
    const double w0 = dsp::kTwoPi * spk.resonance_hz.v;
    const double re = spk.r_coil.v;
    // Either one at 0 shorts the other: no branch.
    const bool eddy = spk.l_eddy.v > 0.0 && spk.r_eddy.v > 0.0;
    out << "RCOIL out0 c1 " << sp(re) << "\n"
        << "LCOIL c1 " << (eddy ? "c2 " : "m ") << sp(spk.l_coil.v) << "\n";
    if (eddy) {
        out << "LEDDY c2 m " << sp(spk.l_eddy.v) << "\n"
            << "REDDY c2 m " << sp(spk.r_eddy.v) << "\n";
    }
    out << "RRES m 0 " << sp(re * spk.q_mechanical.v / spk.q_electrical.v) << "\n"
        << "LRES m 0 " << sp(re / (w0 * spk.q_electrical.v)) << "\n"
        << "CRES2 m 0 " << sp(spk.q_electrical.v / (w0 * re)) << "\n"
        << "BFB fb 0 V=" << sp(s.feedback_tap.v) << "*v(out0)\n"
        << ".ends " << name << "\n";
    return out.str();
}

}  // namespace sonora::measure
