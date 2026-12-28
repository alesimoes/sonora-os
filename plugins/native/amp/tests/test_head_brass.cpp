// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brass (heads/brass.cpp) against a second solution of its circuit: the
// netlists below are typed again from note section 2, with node names, and
// solved by the small nodal analysis here (a DC Newton, then a complex AC
// solve of the linearised circuit). They share nothing with CircuitCell but
// the triode law. Then every control of the panel, the tone stack against the
// closed form, and the sign of the feedback loop.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "heads/loaded_spec.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/tone_stack.h"

namespace {

using namespace sonora;
using namespace sonora::native::amp;
using Cx = std::complex<double>;
constexpr std::uint32_t kBrassRow = 1;  // of kHeads

int failures = 0;
void expect(bool ok, const char* what, double value) {
    if (ok) return;
    ++failures;
    std::fprintf(stderr, "FAIL %s (%.6g)\n", what, value);
}
double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

// --- The second solver ---

struct Two {
    std::string a, b;
    double v;
};
struct Valve {
    std::string g, p, k;
};
struct Net {
    std::vector<Two> r, c;
    std::vector<Valve> v;
    std::map<std::string, double> held;  // supplies, ground and sources: DC volts

    Net() { held = {{"0", 0.0}, {"in", 0.0}, {"fb", 0.0}}; }
    Net& R(const std::string& a, const std::string& b, double ohms) { return r.push_back({a, b, ohms}), *this; }
    Net& C(const std::string& a, const std::string& b, double f) { return c.push_back({a, b, f}), *this; }
    Net& V(const std::string& g, const std::string& p, const std::string& k) { return v.push_back({g, p, k}), *this; }
    Net& B(const std::string& n, double volts) { return held[n] = volts, *this; }
};

std::vector<std::string> unknowns(const Net& n) {
    std::map<std::string, int> seen;
    for (const auto& e : n.r) seen[e.a] = seen[e.b] = 1;
    for (const auto& e : n.c) seen[e.a] = seen[e.b] = 1;
    for (const auto& t : n.v) seen[t.g] = seen[t.p] = seen[t.k] = 1;
    std::vector<std::string> out;
    for (const auto& s : seen)
        if (n.held.count(s.first) == 0) out.push_back(s.first);
    return out;
}

template <class T>
std::vector<T> gauss(std::vector<std::vector<T>> a, std::vector<T> b) {
    const std::size_t n = b.size();
    for (std::size_t col = 0; col < n; ++col) {
        std::size_t best = col;
        for (std::size_t row = col + 1; row < n; ++row)
            if (std::abs(a[row][col]) > std::abs(a[best][col])) best = row;
        std::swap(a[col], a[best]);
        std::swap(b[col], b[best]);
        for (std::size_t row = col + 1; row < n; ++row) {
            const T m = a[row][col] / a[col][col];
            for (std::size_t k = col; k < n; ++k) a[row][k] -= m * a[col][k];
            b[row] -= m * b[col];
        }
    }
    std::vector<T> x(n);
    for (std::size_t i = n; i-- > 0;) {
        T sum = b[i];
        for (std::size_t k = i + 1; k < n; ++k) sum -= a[i][k] * x[k];
        x[i] = sum / a[i][i];
    }
    return x;
}

dsp::TriodeCurrents valve_at(double vgk, double vpk) {
    return dsp::triode_currents(dsp::TriodeLaw::Dempwolf, dsp::TriodeDevice{}, vgk, vpk);
}

// Current leaving each unknown node, capacitors open.
std::vector<double> residual(const Net& n, const std::vector<std::string>& names, const std::map<std::string, double>& v) {
    std::map<std::string, double> out;
    for (const auto& e : n.r) {
        const double i = (v.at(e.a) - v.at(e.b)) / e.v;
        out[e.a] += i;
        out[e.b] -= i;
    }
    for (const auto& t : n.v) {
        const auto i = valve_at(v.at(t.g) - v.at(t.k), v.at(t.p) - v.at(t.k));
        out[t.p] += i.ip;
        out[t.g] += i.ig;
        out[t.k] -= i.ip + i.ig;
    }
    std::vector<double> f;
    for (const auto& name : names) f.push_back(out[name] + 1e-12 * v.at(name));  // a node with capacitors only
    return f;
}

std::map<std::string, double> operating_point(const Net& n) {
    const auto names = unknowns(n);
    std::map<std::string, double> v = n.held;
    for (const auto& name : names) v[name] = 0.0;
    for (const auto& t : n.v) v[t.p] = 200.0, v[t.k] = 1.0;
    for (int it = 0; it < 400; ++it) {
        const auto f = residual(n, names, v);
        std::vector<std::vector<double>> j(names.size(), std::vector<double>(names.size()));
        for (std::size_t c = 0; c < names.size(); ++c) {
            auto w = v;
            w[names[c]] += 1e-6;
            const auto g = residual(n, names, w);
            for (std::size_t r = 0; r < names.size(); ++r) j[r][c] = (g[r] - f[r]) / 1e-6;
        }
        const auto dx = gauss(j, f);
        double worst = 0.0;
        for (double d : dx) worst = std::max(worst, std::abs(d));
        const double damp = std::min(1.0, 20.0 / std::max(worst, 1e-30));
        for (std::size_t c = 0; c < names.size(); ++c) v[names[c]] -= damp * dx[c];
        if (worst < 1e-7) break;
    }
    return v;
}

// Response at node `out` to 1 V on "in".
Cx response(const Net& n, const std::map<std::string, double>& op, double hz, const std::string& out) {
    const auto names = unknowns(n);
    std::map<std::string, std::size_t> at_index;
    for (std::size_t i = 0; i < names.size(); ++i) at_index[names[i]] = i;
    std::vector<std::vector<Cx>> y(names.size(), std::vector<Cx>(names.size()));
    std::vector<Cx> rhs(names.size());
    // Current g (v_cp - v_cn) flowing from node `from` to node `to`.
    const auto add = [&](const std::string& from, const std::string& to, const std::string& cp,
                         const std::string& cn, Cx g) {
        const auto row = [&](const std::string& node, double sign) {
            if (at_index.count(node) == 0) return;
            const std::size_t r = at_index[node];
            const auto col = [&](const std::string& ctl, double s) {
                if (at_index.count(ctl) != 0)
                    y[r][at_index[ctl]] += sign * s * g;
                else if (ctl == "in")
                    rhs[r] -= sign * s * g;
            };
            col(cp, 1.0);
            col(cn, -1.0);
        };
        row(from, 1.0);
        row(to, -1.0);
    };
    const Cx jw(0.0, dsp::kTwoPi * hz);
    for (const auto& e : n.r) add(e.a, e.b, e.a, e.b, 1.0 / e.v);
    for (const auto& e : n.c) add(e.a, e.b, e.a, e.b, jw * e.v);
    for (const auto& t : n.v) {
        const auto i = valve_at(op.at(t.g) - op.at(t.k), op.at(t.p) - op.at(t.k));
        add(t.p, t.k, t.g, t.k, i.dip_dvgk);
        add(t.p, t.k, t.p, t.k, i.dip_dvpk);
        add(t.g, t.k, t.g, t.k, i.dig_dvgk);
        add(t.g, t.p, t.g, t.p, jw * dsp::TriodeDevice{}.c_gp);
    }
    for (std::size_t i = 0; i < names.size(); ++i) y[i][i] += 1e-12;
    const auto x = gauss(y, rhs);
    return x[at_index.at(out)];
}

// --- The circuit, typed again ---

struct Knobs {
    double vol1 = 1.0, vol2 = 1.0, bass = 1.0, middle = 0.5, treble = 0.5, presence = 0.5;
};

// A pot of `ohms` with its wiper at p, 0 at the node `lo`; never quite 0 ohm.
void split_pot(Net& n, const std::string& hi, const std::string& w, const std::string& lo, double ohms, double p) {
    n.R(hi, w, std::max(1.0, ohms * (1.0 - p)));
    n.R(w, lo, std::max(1.0, ohms * p));
}
// An audio pot, checked only at its ends.
void volume(Net& n, const std::string& top, const std::string& w, double p) { split_pot(n, top, w, "0", 1e6, p); }

// The stack from node `u`; pre keeps names apart.
void stack(Net& n, const std::string& u, const std::string& o, const Knobs& k) {
    n.C(u, "a", 500e-12);
    split_pot(n, "a", o, "c", 250e3, k.treble);
    n.R(u, "s", 33e3).C("s", "c", 22e-9);
    n.R("c", "e", std::max(1.0, 1e6 * k.bass));
    split_pot(n, "e", "wm", "0", 25e3, k.middle);
    n.C("s", "wm", 22e-9);
}

// One common-cathode valve with plate and cathode parts.
void stage(Net& n, const std::string& g, const std::string& p, const std::string& k, double rk, double ck,
           double supply) {
    n.B("B" + p, supply).R("B" + p, p, 100e3).R(k, "0", rk).C(k, "0", ck).V(g, p, k);
}

Net first_stage(const Knobs& kn) {
    Net n;
    n.R("in", "g1", 68e3);
    stage(n, "g1", "p1", "k1", 2.7e3, 0.68e-6, 300.0);
    n.C("p1", "t1", 22e-9);
    volume(n, "t1", "w1", kn.vol1);
    n.R("w1", "x1", 470e3).C("w1", "x1", 470e-12).C("x1", "0", 135e-12);
    return n;
}

void driver_and_stack(Net& n, const Knobs& kn) {
    stage(n, "g3", "p3", "k3", 820.0, 0.68e-6, 330.0);
    n.V("p3", "Bp3", "f").R("f", "0", 100e3);
    stack(n, "f", "o", kn);
    n.C("o", "x3", 22e-9).R("x3", "0", 1e6);
}

Net second_stage(const Knobs& kn) {
    Net n;
    n.C("in", "t1", 22e-9);
    volume(n, "t1", "w1", kn.vol1);
    n.R("w1", "g2", 470e3).C("w1", "g2", 470e-12);
    stage(n, "g2", "p2", "k2", 820.0, 0.68e-6, 300.0);
    n.C("p2", "t2", 22e-9);
    volume(n, "t2", "w2", kn.vol2);
    n.R("w2", "x2", 470e3).C("w2", "x2", 500e-12).C("x2", "0", 135e-12);
    return n;
}

Net third_stage(const Knobs& kn) {
    Net n;
    n.C("in", "t2", 22e-9);
    volume(n, "t2", "w2", kn.vol2);
    n.R("w2", "g3", 470e3).C("w2", "g3", 500e-12);
    driver_and_stack(n, kn);
    return n;
}

// The whole cascade preamp, no cut.
Net uncut_cascade(const Knobs& kn) {
    Net n;
    n.R("in", "g1", 68e3);
    stage(n, "g1", "p1", "k1", 2.7e3, 0.68e-6, 300.0);
    n.C("p1", "t1", 22e-9);
    volume(n, "t1", "w1", kn.vol1);
    n.R("w1", "g2", 470e3).C("w1", "g2", 470e-12);
    stage(n, "g2", "p2", "k2", 820.0, 0.68e-6, 300.0);
    n.C("p2", "t2", 22e-9);
    volume(n, "t2", "w2", kn.vol2);
    n.R("w2", "g3", 470e3).C("w2", "g3", 500e-12);
    driver_and_stack(n, kn);
    return n;
}

// The two channels as drawn, into the mixing node; `into` adds what follows.
Net both(const Knobs& kn) {
    Net n;
    n.R("in", "g1", 68e3).R("in", "g2", 68e3);
    stage(n, "g1", "p1", "k1", 2.7e3, 0.68e-6, 300.0);
    stage(n, "g2", "p2", "k2", 820.0, 250e-6, 300.0);
    n.C("p1", "t1", 2.2e-9);
    volume(n, "t1", "w1", kn.vol1);
    n.C("t1", "w1", 5e-9).R("w1", "mix", 470e3).C("w1", "mix", 500e-12);
    n.C("p2", "t2", 22e-9);
    volume(n, "t2", "w2", kn.vol2);
    n.R("w2", "mix", 470e3);
    return n;
}

Net mixed_stage(const Knobs& kn) {
    Net n;
    n.R("in", "g3", 235e3).C("in", "g3", 500e-12);
    driver_and_stack(n, kn);
    return n;
}

Net uncut_jumpered(const Knobs& kn) {
    Net n = both(kn);
    stage(n, "mix", "p3", "k3", 820.0, 0.68e-6, 330.0);
    n.V("p3", "Bp3", "f").R("f", "0", 100e3);
    stack(n, "f", "o", kn);
    n.C("o", "x3", 22e-9).R("x3", "0", 1e6);
    return n;
}

Net inverter_net(const Knobs& kn) {
    Net n;
    stack(n, "in", "o", kn);
    n.C("o", "g1", 22e-9).R("g1", "j", 1e6).R("g2", "j", 1e6).R("k", "j", 470.0).R("j", "f", 10e3);
    split_pot(n, "f", "pw", "0", 5e3, kn.presence);
    n.C("pw", "0", 100e-9).R("fb", "f", 47e3).C("g2", "f", 100e-9);
    n.B("B", 400.0).R("B", "p1", 82e3).R("B", "p2", 100e3).C("p1", "p2", 47e-12);
    n.C("p1", "l1", 22e-9).R("l1", "0", 220e3).C("p2", "l2", 22e-9).R("l2", "0", 220e3);
    n.V("g1", "p1", "k").V("g2", "p2", "k");
    return n;
}

// --- The model ---

std::vector<double> controls(const Knobs& k) {
    std::vector<double> c(kHeadKnobCount, 0.5);
    c[at(HeadKnob::Gain)] = k.vol1;
    c[at(HeadKnob::Gain2)] = k.vol2;
    c[at(HeadKnob::Bass)] = k.bass;
    c[at(HeadKnob::Middle)] = k.middle;
    c[at(HeadKnob::Treble)] = k.treble;
    c[at(HeadKnob::Presence)] = k.presence;
    return c;
}

// The head's cells and inverter prepared in a row; the inverter is last.
struct Chain {
    HeadSpec h;
    std::vector<dsp::CircuitCell> cell;
    std::vector<double> rest_in;

    Chain(bool cascade, const Knobs& k) {
        HeadSwitches s;
        s.cascade = cascade;
        h = brass(s);
        const auto pos = controls(k);
        cell.resize(h.cells + 1);
        double v = 0.0;
        for (std::uint32_t i = 0; i <= h.cells; ++i) {
            const dsp::CircuitSpec& spec = i < h.cells ? h.cell[i] : h.inverter;
            const char* error = "";
            rest_in.push_back(v);
            const bool ok = cell[i].prepare(spec, 192000.0, v, pos.data(), kHeadKnobCount, &error);
            expect(ok, error, i);
            if (ok) v = cell[i].rest_voltage(spec.output[0]);
        }
    }
    const dsp::CircuitSpec& spec(std::uint32_t i) const { return i < h.cells ? h.cell[i] : h.inverter; }
    Cx stage(std::uint32_t i, double hz) const { return cell[i].small_signal(hz, 0); }
    // Guitar to the inverter's plate A.
    double gain_db(double hz) const {
        double sum = 0.0;
        for (std::uint32_t i = 0; i <= h.cells; ++i) sum += db(std::abs(stage(i, hz)));
        return sum;
    }
};

const double kHz[] = {50.0, 100.0, 220.0, 440.0, 1000.0, 2000.0, 4000.0, 8000.0};

void stage_matches(const Chain& m, std::uint32_t i, const Net& net, const std::string& out, const char* what) {
    const auto op = operating_point(net);
    const double rest = m.cell[i].rest_voltage(m.spec(i).output[0]);
    expect(std::abs(rest - op.at(out)) <= 0.01 * std::abs(op.at(out)) + 0.01, what, rest - op.at(out));
    for (double f : kHz) {
        const double d = db(std::abs(m.stage(i, f))) - db(std::abs(response(net, op, f, out)));
        expect(std::abs(d) <= 0.2, what, d);
    }
}

void test_stages() {
    const Knobs k;
    const Chain on(true, k);
    stage_matches(on, 0, first_stage(k), "p1", "first stage, dB or V");
    stage_matches(on, 1, second_stage(k), "p2", "second stage, dB or V");
    stage_matches(on, 2, third_stage(k), "f", "driver and follower, dB or V");
    const Chain off(false, k);
    stage_matches(off, 0, both(k), "mix", "both channels, dB or V");
    stage_matches(off, 1, mixed_stage(k), "f", "mixed driver, dB or V");
}

// The cut into cells against one solve of the whole preamp. Jumpered, the
// mixing node's impedance is a two-part stand-in without the pots, which shows
// in the Miller roll-off: a wider bar and a lower top.
void test_uncut() {
    const Knobs k;
    for (const bool cascade : {true, false}) {
        const Chain m(cascade, k);
        const Net net = cascade ? uncut_cascade(k) : uncut_jumpered(k);
        const auto op = operating_point(net);
        for (double f : kHz) {
            if (!cascade && f > 5000.0) continue;
            double got = 0.0;
            for (std::uint32_t i = 0; i < m.h.cells; ++i) got += db(std::abs(m.stage(i, f)));
            const double d = got - db(std::abs(response(net, op, f, "f")));
            expect(std::abs(d) <= (cascade ? 0.5 : 1.5), cascade ? "uncut cascade, dB" : "uncut jumpered, dB", d);
        }
    }
}

void test_tone_stack() {
    const dsp::ToneStackCircuit values = {250e3, 1e6, 25e3, 33e3, 500e-12, 22e-9, 22e-9};
    for (const double bass : {0.0, 1.0}) {
        for (const double mid : {0.0, 0.5, 1.0}) {
            for (const double treble : {0.0, 0.5, 1.0}) {
                Knobs k;
                k.bass = bass, k.middle = mid, k.treble = treble;
                Net alone;
                stack(alone, "in", "o", k);
                const auto op = operating_point(alone);
                const Chain m(true, k);
                const Net full = inverter_net(k);
                const auto full_op = operating_point(full);
                for (double f : kHz) {
                    const double want = db(std::abs(dsp::tone_stack_response(values, treble, bass, mid, f)));
                    const double got = db(std::abs(response(alone, op, f, "o")));
                    // The 1 ohm ends of this netlist's pots against true zeros.
                    if (want > -60.0) expect(std::abs(got - want) <= 0.1, "stack against closed form, dB", got - want);
                    const double plate = db(std::abs(response(full, full_op, f, "p1")));
                    const double d = db(std::abs(m.stage(m.h.cells, f))) - plate;
                    if (plate > -40.0) expect(std::abs(d) <= 0.2, "stack and inverter, dB", d);
                }
            }
        }
    }
}

void rises(const Knobs& lo, const Knobs& hi, bool cascade, double hz, double by, const char* what) {
    const double d = Chain(cascade, hi).gain_db(hz) - Chain(cascade, lo).gain_db(hz);
    expect(d > by, what, d);
}

// Plate A's swing for 100 mV of a sine on the feedback source.
double feedback_swing(double presence, double hz) {
    Knobs k;
    k.presence = presence;
    Chain m(true, k);
    dsp::CircuitCell& inv = m.cell[m.h.cells];
    const double in = m.rest_in.back();
    double lo = 1e9, hi = -1e9, out[2] = {};
    const int n = 96000;
    for (int i = 0; i < n; ++i) {
        inv.solve(in, 0.1 * std::sin(dsp::kTwoPi * hz * i / 192000.0), out);
        inv.commit();
        if (i < n / 2) continue;
        lo = std::min(lo, out[0]);
        hi = std::max(hi, out[0]);
    }
    return hi - lo;
}

void test_controls() {
    for (const bool cascade : {true, false}) {
        Knobs lo, hi;
        lo.vol1 = 0.5;
        rises(lo, hi, cascade, 1000.0, 1.0, "gain does nothing, dB");
        lo = Knobs{};
        lo.vol2 = 0.5;
        rises(lo, hi, cascade, 1000.0, 1.0, "gain_2 does nothing, dB");
    }
    Knobs lo, hi;
    lo.bass = 0.0, hi.bass = 1.0;
    rises(lo, hi, true, 60.0, 3.0, "bass, dB at 60 Hz");
    lo = hi = Knobs{};
    lo.middle = 0.0, hi.middle = 1.0;
    rises(lo, hi, true, 500.0, 3.0, "middle, dB at 500 Hz");
    lo = hi = Knobs{};
    lo.treble = 0.0, hi.treble = 1.0;
    rises(lo, hi, true, 5000.0, 3.0, "treble, dB at 5 kHz");

    const double bright = db(feedback_swing(1.0, 5000.0) / feedback_swing(0.0, 5000.0));
    expect(bright < -6.0, "presence does not take the top out of the feedback, dB", bright);
    const double low = db(feedback_swing(1.0, 80.0) / feedback_swing(0.0, 80.0));
    expect(std::abs(low) < 1.5, "presence moves the bass, dB", low);

    const Knobs k;
    const Chain on(true, k), off(false, k);
    expect(on.h.cells == 3 && off.h.cells == 2, "cascade does not change the stages", on.h.cells);
    const double more = on.gain_db(1000.0) - off.gain_db(1000.0);
    expect(more > 10.0, "cascade adds no gain, dB", more);
}

// Negative feedback: plate A, the driven side's, opposes the guitar, and the
// load opposes plate A, so what returns to the tail is in phase with the input.
void test_loop_sign() {
    const Knobs k;
    Chain m(true, k);
    const std::uint32_t last = m.h.cells;
    const double h = m.stage(last, 1000.0).real();
    expect(h < 0.0, "plate A does not oppose the input", h);
    const double a = m.cell[last].rest_voltage(m.h.inverter.output[0]);
    const double b = m.cell[last].rest_voltage(m.h.inverter.output[1]);
    dsp::PowerStage power;
    const char* error = "";
    const HeadSpec loaded = native::suites::amp_heads::matched_head(kBrassRow, {}, &error);
    if (loaded.cells == 0) {
        expect(false, error, 0);
        return;
    }
    if (!power.prepare(loaded.power, 192000.0, a, b, &error)) {
        expect(false, error, 0);
        return;
    }
    double sum = 0.0;
    for (int i = 0; i < 19200; ++i) {
        const double s = std::sin(dsp::kTwoPi * 1000.0 * i / 192000.0);
        const double load = power.solve(a + 2.0 * s, b - 2.0 * s);
        power.commit();
        if (i >= 9600) sum += load * s;
    }
    expect(sum < 0.0, "the feedback loop is positive: the load follows plate A", sum);
}

}  // namespace

int main() {
    test_stages();
    test_uncut();
    test_tone_stack();
    test_controls();
    test_loop_sign();
    return failures == 0 ? 0 : 1;
}
