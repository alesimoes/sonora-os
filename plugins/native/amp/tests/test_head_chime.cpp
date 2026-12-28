// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "chime" head (ADR-0417 section 6):
//  (a) each of its cells against a second netlist, written here from section 5
//      of brain/research/2026-12-27-classic-heads-circuit-values.md and solved
//      by the small nodal solver below, not by CircuitCell. Pots stand at
//      their ends only, so no taper law is assumed. 0.2 dB, 20 Hz to 10 kHz.
//      The device law (triode_currents) is the one thing shared.
//  (b) every control of its panel does what its name says;
//  (c) the power stage's printed values.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../src/heads/heads.h"
#include "sonora/dsp/circuit_cell.h"

namespace {

using namespace sonora;
namespace amp = sonora::native::amp;
using amp::HeadKnob;
using Cplx = std::complex<double>;

int failures = 0;

void check(bool ok, const std::string& what, double got) {
    std::printf("%s %s: %.3f\n", ok ? "ok  " : "FAIL", what.c_str(), got);
    if (!ok) ++failures;
}

// --- the reference netlist -------------------------------------------------

struct Net {
    struct Two {
        std::string a, b;
        double value;
    };
    struct Valve {
        std::string g, p, k;
    };
    std::vector<Two> r, c;
    std::vector<Valve> v;
    std::map<std::string, double> fixed{{"0", 0.0}};  // DC volts of source nodes
    std::vector<std::string> nodes;                   // the unknowns

    void res(const std::string& a, const std::string& b, double ohms) {
        r.push_back({a, b, std::max(ohms, 1.0)});  // a pot's end is a wire
        see(a), see(b);
    }
    void cap(const std::string& a, const std::string& b, double f) {
        c.push_back({a, b, f});
        see(a), see(b);
    }
    void valve(const std::string& g, const std::string& p, const std::string& k) {
        v.push_back({g, p, k});
        see(g), see(p), see(k);
    }
    void see(const std::string& n) {
        if (!fixed.count(n) && std::find(nodes.begin(), nodes.end(), n) == nodes.end()) nodes.push_back(n);
    }
    int index(const std::string& n) const {
        const auto it = std::find(nodes.begin(), nodes.end(), n);
        return it == nodes.end() ? -1 : static_cast<int>(it - nodes.begin());
    }
};

template <class T>
std::vector<T> solve_linear(std::vector<std::vector<T>> a, std::vector<T> b) {
    const std::size_t n = b.size();
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t best = i;
        for (std::size_t j = i + 1; j < n; ++j)
            if (std::abs(a[j][i]) > std::abs(a[best][i])) best = j;
        std::swap(a[i], a[best]), std::swap(b[i], b[best]);
        for (std::size_t j = i + 1; j < n; ++j) {
            const T f = a[j][i] / a[i][i];
            for (std::size_t k = i; k < n; ++k) a[j][k] -= f * a[i][k];
            b[j] -= f * b[i];
        }
    }
    for (std::size_t i = n; i-- > 0;) {
        for (std::size_t k = i + 1; k < n; ++k) b[i] -= a[i][k] * b[k];
        b[i] /= a[i][i];
    }
    return b;
}

// Stamps an admittance between two nodes; a source node's voltage goes right.
template <class T>
void stamp(const Net& net, std::vector<std::vector<T>>& m, std::vector<T>& rhs, const std::string& a,
           const std::string& b, T y, const std::map<std::string, T>& src) {
    const std::array<std::pair<int, int>, 2> ends{{{net.index(a), net.index(b)}, {net.index(b), net.index(a)}}};
    const std::array<std::string, 2> other{b, a};
    for (int e = 0; e < 2; ++e) {
        const int i = ends[e].first, j = ends[e].second;
        if (i < 0) continue;
        m[i][i] += y;
        if (j >= 0) m[i][j] -= y;
        else rhs[i] += y * src.at(other[e]);
    }
}

double volts(const Net& net, const std::vector<double>& x, const std::string& n) {
    const int i = net.index(n);
    return i < 0 ? net.fixed.at(n) : x[i];
}

// A current `g` times the voltage (cp - cn), out of node `from` into `to`.
template <class T>
void transfer(const Net& net, std::vector<std::vector<T>>& m, std::vector<T>& rhs, const std::string& from,
              const std::string& to, const std::string& cp, const std::string& cn, T g,
              const std::map<std::string, T>& src) {
    for (const auto& [row, sign] : {std::pair<int, double>{net.index(from), 1.0}, {net.index(to), -1.0}}) {
        if (row < 0) continue;
        for (const auto& [node, s] : {std::pair<std::string, double>{cp, 1.0}, {cn, -1.0}}) {
            const int col = net.index(node);
            if (col >= 0) m[row][col] += T(sign * s) * g;
            else rhs[row] -= T(sign * s) * g * src.at(node);
        }
    }
}

// Newton on the DC circuit (capacitors open), steps bounded to 2 V.
std::vector<double> operating_point(const Net& net) {
    const std::size_t n = net.nodes.size();
    std::vector<double> x(n, 0.0);
    const dsp::TriodeDevice d;
    for (int it = 0; it < 2000; ++it) {
        std::vector<std::vector<double>> m(n, std::vector<double>(n, 0.0));
        std::vector<double> rhs(n, 0.0);
        for (const auto& r : net.r) stamp(net, m, rhs, r.a, r.b, 1.0 / r.value, net.fixed);
        for (std::size_t i = 0; i < n; ++i) m[i][i] += 1e-12, rhs[i] += 1e-12 * x[i];
        for (const auto& t : net.v) {
            const double vgk = volts(net, x, t.g) - volts(net, x, t.k), vpk = volts(net, x, t.p) - volts(net, x, t.k);
            const auto i = dsp::triode_currents(dsp::TriodeLaw::Dempwolf, d, vgk, vpk);
            transfer(net, m, rhs, t.p, t.k, t.g, t.k, i.dip_dvgk, net.fixed);
            transfer(net, m, rhs, t.p, t.k, t.p, t.k, i.dip_dvpk, net.fixed);
            transfer(net, m, rhs, t.g, t.k, t.g, t.k, i.dig_dvgk, net.fixed);
            const double ip0 = i.ip - i.dip_dvgk * vgk - i.dip_dvpk * vpk, ig0 = i.ig - i.dig_dvgk * vgk;
            if (const int p = net.index(t.p); p >= 0) rhs[p] -= ip0;
            if (const int g = net.index(t.g); g >= 0) rhs[g] -= ig0;
            if (const int k = net.index(t.k); k >= 0) rhs[k] += ip0 + ig0;
        }
        const std::vector<double> next = solve_linear(m, rhs);
        double worst = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double step = std::clamp(next[i] - x[i], -2.0, 2.0);
            x[i] += step;
            worst = std::max(worst, std::abs(step));
        }
        if (worst < 1e-9) break;
    }
    return x;
}

// Small signal for 1 V on the source "in", at a node.
Cplx response(const Net& net, double hz, const std::string& out) {
    const std::vector<double> op = operating_point(net);
    const std::size_t n = net.nodes.size();
    std::vector<std::vector<Cplx>> m(n, std::vector<Cplx>(n));
    std::vector<Cplx> rhs(n);
    std::map<std::string, Cplx> src;
    for (const auto& [name, v] : net.fixed) src[name] = name == "in" ? 1.0 : 0.0;
    const Cplx jw(0.0, 2.0 * 3.14159265358979323846 * hz);
    const dsp::TriodeDevice d;
    for (const auto& r : net.r) stamp(net, m, rhs, r.a, r.b, Cplx(1.0 / r.value), src);
    for (const auto& c : net.c) stamp(net, m, rhs, c.a, c.b, jw * c.value, src);
    for (const auto& t : net.v) {
        const auto i = dsp::triode_currents(dsp::TriodeLaw::Dempwolf, d, volts(net, op, t.g) - volts(net, op, t.k),
                                            volts(net, op, t.p) - volts(net, op, t.k));
        stamp(net, m, rhs, t.g, t.p, jw * d.c_gp, src);
        transfer(net, m, rhs, t.p, t.k, t.g, t.k, Cplx(i.dip_dvgk), src);
        transfer(net, m, rhs, t.p, t.k, t.p, t.k, Cplx(i.dip_dvpk), src);
        transfer(net, m, rhs, t.g, t.k, t.g, t.k, Cplx(i.dig_dvgk), src);
    }
    const std::vector<Cplx> x = solve_linear(m, rhs);
    const int o = net.index(out);
    return o < 0 ? src.at(out) : x[o];
}

// Controls at 0 or 10.
struct Ends {
    bool volume = true, treble = true, bass = true, cut = false, bright = false;
};

Net input_reference(const Ends& e) {
    Net n;
    n.fixed["in"] = 0.0, n.fixed["ht"] = 275.0;
    n.res("in", "g", 68e3), n.res("g", "0", 1e6);
    n.res("ht", "p", 220e3), n.res("ht", "q", 220e3), n.res("h", "0", 1e6);
    n.res("k", "0", 1.5e3), n.cap("k", "0", 25e-6);
    n.valve("g", "p", "k"), n.valve("h", "q", "k");
    n.cap("p", "vt", 500e-12);
    n.res("vt", "vw", e.volume ? 0.0 : 500e3), n.res("vw", "0", e.volume ? 500e3 : 0.0);
    n.res("vt", "br", e.bright ? 0.0 : 10e6), n.cap("br", "vw", 100e-12);
    return n;
}

Net stack_reference(const Ends& e, double v1_plate) {
    Net n;
    n.fixed["in"] = v1_plate, n.fixed["ht"] = 275.0;
    n.cap("in", "vt", 500e-12);
    n.res("vt", "vw", e.volume ? 0.0 : 500e3), n.res("vw", "0", e.volume ? 500e3 : 0.0);
    n.res("vt", "br", e.bright ? 0.0 : 10e6), n.cap("br", "vw", 100e-12);
    n.res("ht", "p", 100e3), n.res("k", "0", 1.5e3), n.res("f", "0", 56e3);
    n.valve("vw", "p", "k"), n.valve("p", "ht", "f");
    n.cap("f", "tt", 50e-12), n.res("f", "s", 100e3);
    n.cap("s", "tb", 22e-9), n.cap("s", "m", 22e-9);
    n.res("tt", "o", e.treble ? 0.0 : 1e6), n.res("o", "tb", e.treble ? 1e6 : 0.0);
    n.res("tb", "m", e.bass ? 1e6 : 0.0), n.res("m", "0", e.bass ? 0.0 : 1e6), n.res("m", "0", 10e3);
    n.cap("o", "ng", 47e-9), n.res("ng", "nj", 1e6), n.res("nj", "0", 47e3);
    return n;
}

Net inverter_reference(const Ends& e) {
    Net n;
    n.fixed["in"] = 0.0, n.fixed["ht"] = 275.0;
    n.cap("in", "g1", 47e-9), n.cap("g2", "0", 47e-9);
    n.res("g1", "j", 1e6), n.res("g2", "j", 1e6), n.res("k", "j", 1.2e3), n.res("j", "0", 47e3);
    n.res("ht", "p1", 100e3), n.res("ht", "p2", 100e3);
    n.valve("g1", "p1", "k"), n.valve("g2", "p2", "k");
    n.cap("p1", "c", 4.7e-9), n.res("c", "p2", e.cut ? 0.0 : 250e3);
    n.cap("p1", "o1", 100e-9), n.res("o1", "0", 220e3);
    n.cap("p2", "o2", 100e-9), n.res("o2", "0", 220e3);
    return n;
}

// --- the head --------------------------------------------------------------

using Knobs = std::array<double, amp::kHeadKnobCount>;

Knobs knobs(const Ends& e) {
    Knobs k;
    k.fill(0.5);
    k[amp::at(HeadKnob::Gain)] = e.volume;
    k[amp::at(HeadKnob::Treble)] = e.treble;
    k[amp::at(HeadKnob::Bass)] = e.bass;
    k[amp::at(HeadKnob::Cut)] = e.cut;
    k[amp::at(HeadKnob::Bright)] = e.bright;
    return k;
}

bool prepare(dsp::CircuitCell& cell, const dsp::CircuitSpec& spec, double input_v, const Knobs& k) {
    const char* error = "";
    const bool ok = cell.prepare(spec, 192000.0, input_v, k.data(), amp::kHeadKnobCount, &error);
    if (!ok) check(false, std::string(spec.name) + " does not prepare, " + error, 0.0);
    return ok;
}

double db(Cplx x) { return 20.0 * std::log10(std::abs(x) + 1e-12); }

constexpr double kHz[] = {20, 50, 82, 200, 500, 1000, 2000, 5000, 10000};

// The largest difference in dB, where the reference is within 60 dB of unity or above.
void compare(const dsp::CircuitCell& cell, const Net& ref, const std::string& out, const std::string& what) {
    double worst = 0.0;
    for (const double hz : kHz) {
        const double want = db(response(ref, hz, out));
        if (want > -60.0) worst = std::max(worst, std::abs(db(cell.small_signal(hz, 0)) - want));
    }
    check(worst <= 0.2, what + " against the netlist, dB", worst);
}

void against_netlist(const amp::HeadSpec& h) {
    const Ends settings[] = {{}, {true, false, true, false, false}, {true, true, false, true, false},
                             {false, false, false, false, true}};
    int number = 0;
    for (const Ends& e : settings) {
        const std::string at = ", setting " + std::to_string(number++);
        dsp::CircuitCell first, second, pi;
        if (!prepare(first, h.cell[0], 0.0, knobs(e))) return;
        const Net in = input_reference(e);
        compare(first, in, "p", "input stage" + at);
        const double plate = volts(in, operating_point(in), "p");
        check(std::abs(first.rest_voltage(h.cell[0].output[0]) / plate - 1.0) < 0.01, "first plate at rest, V", plate);
        if (!prepare(second, h.cell[1], plate, knobs(e))) return;
        // Volume at 0 mutes this cell whatever the rest does.
        if (e.volume) compare(second, stack_reference(e, plate), "o", "stack" + at);
        if (!prepare(pi, h.inverter, 0.0, knobs(e))) return;
        const Net ref = inverter_reference(e);
        double worst = 0.0;
        for (const double hz : kHz) {
            const Cplx want = response(ref, hz, "p1") - response(ref, hz, "p2");
            const Cplx got = pi.small_signal(hz, 0) - pi.small_signal(hz, 1);
            worst = std::max(worst, std::abs(db(got) - db(want)));
        }
        check(worst <= 0.2, "inverter against the netlist" + at + ", dB", worst);
    }
}

// The whole linear preamp up to the inverter's plates.
double preamp_db(const amp::HeadSpec& h, const Knobs& k, double hz) {
    Cplx total = 1.0;
    double rest = 0.0;
    for (std::uint32_t i = 0; i < h.cells; ++i) {
        dsp::CircuitCell cell;
        if (!prepare(cell, h.cell[i], rest, k)) return 0.0;
        total *= cell.small_signal(hz, 0);
        rest = cell.rest_voltage(h.cell[i].output[0]);
    }
    dsp::CircuitCell pi;
    if (!prepare(pi, h.inverter, rest, k)) return 0.0;
    return db(total * (pi.small_signal(hz, 0) - pi.small_signal(hz, 1)));
}

// What moving one control from `from` to `to` does at `hz`, dB.
double moved(const amp::HeadSpec& h, HeadKnob which, double from, double to, double hz) {
    Knobs k;
    k.fill(0.5);
    k[amp::at(HeadKnob::Bright)] = 0.0;
    k[amp::at(which)] = from;
    const double before = preamp_db(h, k, hz);
    k[amp::at(which)] = to;
    return preamp_db(h, k, hz) - before;
}

void controls(const amp::HeadSpec& h) {
    double d = moved(h, HeadKnob::Gain, 0.3, 1.0, 1000);
    check(d > 6.0, "volume up is louder at 1 kHz, dB", d);
    d = moved(h, HeadKnob::Treble, 0.0, 1.0, 5000);
    check(d > 6.0, "treble lifts 5 kHz, dB", d);
    d = moved(h, HeadKnob::Bass, 0.0, 1.0, 82);
    check(d > 4.0, "bass lifts 82 Hz, dB", d);
    d = moved(h, HeadKnob::Cut, 0.0, 1.0, 8000);
    check(d < -10.0, "cut takes 8 kHz down, dB", d);
    d = moved(h, HeadKnob::Cut, 0.0, 1.0, 100);
    check(std::abs(d) < 1.0, "cut leaves 100 Hz, dB", d);
    d = moved(h, HeadKnob::Master, 0.5, 1.0, 1000);
    check(d > 6.0, "master up is louder, dB", d);
    // The research note: a rise of more than 8 dB at 10 kHz at half volume;
    // the pot's taper is not on a drawing, so only the direction and size.
    d = moved(h, HeadKnob::Bright, 0.0, 1.0, 10000);
    check(d > 4.0, "bright lifts 10 kHz at half volume, dB", d);

    dsp::CircuitCell m;
    Knobs k;
    k.fill(1.0);
    if (prepare(m, h.cell[2], 0.0, k)) {
        const double flat = db(m.small_signal(1000, 0));
        check(std::abs(flat) < 0.01, "master at 10 is out of circuit, dB", flat);
    }
}

void power_values(const amp::HeadSpec& h) {
    const dsp::PowerStageSpec& p = h.power;
    check(p.tubes_per_side == 2, "four power valves", p.tubes_per_side * 2.0);
    check(p.cathode_ohms.v == 47.0 && p.cathode_f.v == 250e-6 && p.bias_v.v == 0.0, "shared cathode, ohms",
          p.cathode_ohms.v);
    check(p.coupling_f.v == 100e-9 && p.grid_leak_ohms.v == 220e3 && p.grid_stop_ohms.v == 1.5e3 &&
              p.screen_ohms.v == 100.0,
          "grid and screen parts, leak ohms", p.grid_leak_ohms.v);
    check(p.transformer.plate_to_plate_ohms.v == 4e3 && p.rail.idle_v.v == 320.0, "load and rail, V", p.rail.idle_v.v);
}

}  // namespace

int main() {
    const amp::HeadSpec h = amp::chime({});
    check(h.cells == 3, "cells", h.cells);
    if (h.cells != 3) return 1;
    against_netlist(h);
    controls(h);
    power_values(h);
    return failures == 0 ? 0 : 1;
}
