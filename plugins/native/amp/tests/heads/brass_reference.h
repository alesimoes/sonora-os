// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brass typed again from note section 2, with node names, and the small nodal
// analysis that solves it (a DC Newton, then a complex AC solve of the
// linearised circuit): what test_head_brass.cpp holds brass()'s parts list to.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/dsp/triode.h"

namespace sonora::native::suites::amp_heads::brass_reference {

using Cx = std::complex<double>;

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

inline std::vector<std::string> unknowns(const Net& n) {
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
inline std::vector<T> gauss(std::vector<std::vector<T>> a, std::vector<T> b) {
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

inline dsp::TriodeCurrents valve_at(double vgk, double vpk) {
    return dsp::triode_currents(dsp::TriodeLaw::Dempwolf, dsp::TriodeDevice{}, vgk, vpk);
}

// Current leaving each unknown node, capacitors open.
inline std::vector<double> residual(const Net& n, const std::vector<std::string>& names,
                                    const std::map<std::string, double>& v) {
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

inline std::map<std::string, double> operating_point(const Net& n) {
    const auto names = unknowns(n);
    std::map<std::string, double> v = n.held;
    for (const auto& name : names) v[name] = 0.0;
    // A starting guess for the unknown nodes only: the follower's plate is a
    // supply, and overwriting it would solve the circuit at another voltage.
    for (const auto& t : n.v) {
        if (n.held.count(t.p) == 0) v[t.p] = 200.0;
        v[t.k] = 1.0;
    }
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
inline Cx response(const Net& n, const std::map<std::string, double>& op, double hz, const std::string& out) {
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
inline void split_pot(Net& n, const std::string& hi, const std::string& w, const std::string& lo, double ohms,
                      double p) {
    n.R(hi, w, std::max(1.0, ohms * (1.0 - p)));
    n.R(w, lo, std::max(1.0, ohms * p));
}
// An audio pot, checked only at its ends.
inline void volume(Net& n, const std::string& top, const std::string& w, double p) {
    split_pot(n, top, w, "0", 1e6, p);
}

// The stack from node `u`; pre keeps names apart.
inline void stack(Net& n, const std::string& u, const std::string& o, const Knobs& k) {
    n.C(u, "a", 500e-12);
    split_pot(n, "a", o, "c", 250e3, k.treble);
    n.R(u, "s", 33e3).C("s", "c", 22e-9);
    n.R("c", "e", std::max(1.0, 1e6 * k.bass));
    split_pot(n, "e", "wm", "0", 25e3, k.middle);
    n.C("s", "wm", 22e-9);
}

// One common-cathode valve with plate and cathode parts.
inline void stage(Net& n, const std::string& g, const std::string& p, const std::string& k, double rk, double ck,
                  double supply) {
    n.B("B" + p, supply).R("B" + p, p, 100e3).R(k, "0", rk).C(k, "0", ck).V(g, p, k);
}

inline Net first_stage(const Knobs& kn) {
    Net n;
    n.R("in", "g1", 68e3);
    stage(n, "g1", "p1", "k1", 2.7e3, 0.68e-6, 300.0);
    n.C("p1", "t1", 22e-9);
    volume(n, "t1", "w1", kn.vol1);
    n.R("w1", "x1", 470e3).C("w1", "x1", 470e-12).C("x1", "0", 135e-12);
    return n;
}

inline void driver_and_stack(Net& n, const Knobs& kn) {
    stage(n, "g3", "p3", "k3", 820.0, 0.68e-6, 330.0);
    n.V("p3", "Bp3", "f").R("f", "0", 100e3);
    stack(n, "f", "o", kn);
    n.C("o", "x3", 22e-9).R("x3", "0", 1e6);
}

inline Net second_stage(const Knobs& kn) {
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

inline Net third_stage(const Knobs& kn) {
    Net n;
    n.C("in", "t2", 22e-9);
    volume(n, "t2", "w2", kn.vol2);
    n.R("w2", "g3", 470e3).C("w2", "g3", 500e-12);
    driver_and_stack(n, kn);
    return n;
}

// The whole cascade preamp, no cut.
inline Net uncut_cascade(const Knobs& kn) {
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
inline Net both(const Knobs& kn) {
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

inline Net mixed_stage(const Knobs& kn) {
    Net n;
    n.R("in", "g3", 235e3).C("in", "g3", 500e-12);
    driver_and_stack(n, kn);
    return n;
}

inline Net uncut_jumpered(const Knobs& kn) {
    Net n = both(kn);
    stage(n, "mix", "p3", "k3", 820.0, 0.68e-6, 330.0);
    n.V("p3", "Bp3", "f").R("f", "0", 100e3);
    stack(n, "f", "o", kn);
    n.C("o", "x3", 22e-9).R("x3", "0", 1e6);
    return n;
}

inline Net inverter_net(const Knobs& kn) {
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

}  // namespace sonora::native::suites::amp_heads::brass_reference
