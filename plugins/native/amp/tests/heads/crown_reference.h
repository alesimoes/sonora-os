// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Crown head typed again from note section 3, by node name, and the small
// nodal solver that plays it, with its own copy of the triode law: what
// test_head_crown.cpp holds crown_head()'s parts list to.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../../src/heads/head_spec.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/tone_stack.h"

namespace sonora::native::suites::amp_heads::crown_reference {

using amp::HeadKnob;
using Phasor = std::complex<double>;
using Knobs = std::array<double, amp::kHeadKnobCount>;

// --- the netlist -----------------------------------------------------------

struct El {
    char kind;            // R, C, P (pot), V (supply), T (triode: a grid, b plate, w cathode)
    std::string a, b, w;  // P: a the end at 10, b the end at 0, w the wiper
    double v = 0.0;
    HeadKnob knob = HeadKnob::Count;
    bool log = false;
};
using Net = std::vector<El>;
inline El R(const char* a, const char* b, double v) { return {'R', a, b, "", v}; }
inline El C(const char* a, const char* b, double v) { return {'C', a, b, "", v}; }
inline El V(const char* a, double v) { return {'V', a, "", "", v}; }
inline El P(const char* a, const char* w, const char* b, double v, HeadKnob k, bool log) {
    return {'P', a, b, w, v, k, log};
}
inline El T(const char* g, const char* p, const char* k) { return {'T', g, p, k}; }

inline Net input_net() {
    return {R("in", "gnd", 1e6), R("in", "g1", 68e3), V("b1", 325), R("b1", "p1", 100e3), R("k1", "gnd", 2700),
            C("k1", "gnd", 0.68e-6), T("g1", "p1", "k1"),
            C("p1", "c1", 22e-9), R("c1", "top", 470e3), C("c1", "top", 470e-12),
            P("top", "wip", "gnd", 1e6, HeadKnob::Gain, true), C("top", "wip", 1e-9)};
}
inline Net cold_net() {
    return {C("in", "c1", 22e-9), R("c1", "top", 470e3), C("c1", "top", 470e-12),
            P("top", "g2", "gnd", 1e6, HeadKnob::Gain, true), C("top", "g2", 1e-9), V("b1", 325),
            R("b1", "p2", 100e3), R("k2", "gnd", 10e3), T("g2", "p2", "k2"),
            C("p2", "c2", 22e-9), R("c2", "n3", 470e3), C("c2", "n3", 470e-12), R("n3", "gnd", 470e3)};
}
// The stack and the master, from whatever drives "src" to the master's wiper.
inline Net stack_net(const char* src) {
    return {R(src, "slope", 33e3), C(src, "ct", 500e-12), P("ct", "tw", "lo", 250e3, HeadKnob::Treble, false),
            C("slope", "lo", 22e-9), P("lo", "lo", "be", 1e6, HeadKnob::Bass, true), C("slope", "mw", 22e-9),
            P("be", "mw", "gnd", 25e3, HeadKnob::Middle, false)};
}
inline Net follower_net() {
    Net n = {C("in", "c2", 22e-9), R("c2", "g3", 470e3), C("c2", "g3", 470e-12), R("g3", "gnd", 470e3),
             V("b2", 300), R("b2", "p3", 100e3), R("k3", "gnd", 820), R("f", "gnd", 100e3),
             T("g3", "p3", "k3"), T("p3", "b2", "f"),
             P("tw", "mv", "gnd", 1e6, HeadKnob::Master, true), C("mv", "gl", 22e-9), R("gl", "gnd", 1e6)};
    const Net stack = stack_net("f");
    n.insert(n.end(), stack.begin(), stack.end());
    return n;
}
inline Net inverter_net() {
    Net n = {P("tw", "mv", "gnd", 1e6, HeadKnob::Master, true), C("mv", "ga", 22e-9), R("ga", "tail", 1e6),
             R("gb", "tail", 1e6), R("kk", "tail", 470), R("tail", "fbn", 10e3), R("fbn", "gnd", 4700),
             P("fbn", "pw", "gnd", 5e3, HeadKnob::Presence, false), C("pw", "gnd", 100e-9), R("fb", "fbn", 100e3),
             C("gb", "fbn", 100e-9), V("b3", 350), R("b3", "pa", 82e3), R("b3", "pb", 100e3), C("pa", "pb", 47e-12),
             T("ga", "pa", "kk"), T("gb", "pb", "kk"),
             // The two power grids as they are: a coupling and a leak each.
             C("pa", "la", 22e-9), R("la", "gnd", 150e3), C("pb", "lb", 22e-9), R("lb", "gnd", 150e3)};
    const Net stack = stack_net("in");
    n.insert(n.end(), stack.begin(), stack.end());
    return n;
}

// --- the solver ------------------------------------------------------------

// Dempwolf and Zoelzer, DAFx-11, equations 10 to 12, table 1, "RSD-1".
inline void triode(double vgk, double vpk, double& ip, double& ig) {
    const auto soft = [](double z) { return z > 30 ? z + std::log1p(std::exp(-z)) : std::log1p(std::exp(z)); };
    const double ik = 2.242e-3 * std::pow(soft(3.40 * (vpk / 103.2 + vgk)) / 3.40, 1.26);
    ig = 6.177e-4 * std::pow(soft(9.901 * vgk) / 9.901, 1.314) + 8.025e-8;
    ip = ik - ig;
}

double ohms_up(const El& e, const Knobs& k) {  // between wiper and the end at 0
    const double pos = k[static_cast<std::size_t>(e.knob)];
    return e.v * (e.log ? dsp::tone_stack_log_taper(pos) : pos);
}

template <class S>
inline std::vector<S> solve_linear(std::vector<std::vector<S>> a, std::vector<S> y) {
    const std::size_t n = y.size();
    for (std::size_t c = 0; c < n; ++c) {
        std::size_t best = c;
        for (std::size_t r = c + 1; r < n; ++r)
            if (std::abs(a[r][c]) > std::abs(a[best][c])) best = r;
        std::swap(a[c], a[best]);
        std::swap(y[c], y[best]);
        for (std::size_t r = c + 1; r < n; ++r) {
            const S m = a[r][c] / a[c][c];
            for (std::size_t j = c; j < n; ++j) a[r][j] -= m * a[c][j];
            y[r] -= m * y[c];
        }
    }
    for (std::size_t c = n; c-- > 0;) {
        for (std::size_t j = c + 1; j < n; ++j) y[c] -= a[c][j] * y[j];
        y[c] /= a[c][c];
    }
    return y;
}

class Solver {
public:
    Solver(Net net, const Knobs& k, double input_dc) : net_(std::move(net)), k_(k) {
        dc_["gnd"] = 0.0;
        dc_["in"] = input_dc;
        dc_["fb"] = 0.0;
        for (const El& e : net_)
            if (e.kind == 'V') dc_[e.a] = e.v;
        for (const El& e : net_) {
            if (e.kind == 'V') continue;
            for (const std::string& node : {e.a, e.b, e.w})
                if (!node.empty() && dc_.count(node) == 0 && index_.count(node) == 0) {
                    const std::size_t next = index_.size();
                    index_[node] = next;
                }
        }
        operating_point();
    }

    bool converged() const { return converged_; }

    double dc(const std::string& node) const {
        const auto it = index_.find(node);
        return it == index_.end() ? dc_.at(node) : x_[it->second];
    }

    // The phasor at `out` for a unit source on "in" or "fb".
    Phasor ac(double hz, const std::string& out, const std::string& source = "in") const {
        const std::size_t n = index_.size();
        std::vector<std::vector<Phasor>> a(n, std::vector<Phasor>(n));
        std::vector<Phasor> y(n);
        const auto add = [&](const std::string& row, const std::string& col, Phasor v) {
            const auto r = index_.find(row);
            if (r == index_.end()) return;
            const auto c = index_.find(col);
            if (c != index_.end())
                a[r->second][c->second] += v;
            else if (col == source)
                y[r->second] -= v;
        };
        const auto two = [&](const std::string& p, const std::string& q, Phasor g) {
            add(p, p, g);
            add(p, q, -g);
            add(q, q, g);
            add(q, p, -g);
        };
        const Phasor s(0.0, dsp::kTwoPi * hz);
        for (const El& e : net_) {
            if (e.kind == 'R') two(e.a, e.b, 1.0 / e.v);
            if (e.kind == 'C') two(e.a, e.b, s * e.v);
            if (e.kind == 'P') {
                const double down = ohms_up(e, k_);
                two(e.w, e.b, 1.0 / std::max(down, 1.0));
                if (e.w != e.a) two(e.w, e.a, 1.0 / std::max(e.v - down, 1.0));
            }
            if (e.kind != 'T') continue;
            const double vgk = dc(e.a) - dc(e.w), vpk = dc(e.b) - dc(e.w), h = 1e-5;
            double ip0, ig0, ip1, ig1, ip2, ig2;
            triode(vgk - h, vpk, ip0, ig0);
            triode(vgk + h, vpk, ip1, ig1);
            const double gm = (ip1 - ip0) / (2 * h), gg = (ig1 - ig0) / (2 * h);
            triode(vgk, vpk - h, ip0, ig0);
            triode(vgk, vpk + h, ip2, ig2);
            const double gp = (ip2 - ip0) / (2 * h);
            add(e.b, e.a, gm);
            add(e.b, e.b, gp);
            add(e.b, e.w, -gm - gp);
            add(e.a, e.a, gg);
            add(e.a, e.w, -gg);
            add(e.w, e.a, -gm - gg);
            add(e.w, e.b, -gp);
            add(e.w, e.w, gm + gp + gg);
            two(e.a, e.b, s * 2.4e-12);  // grid to plate
        }
        const std::vector<Phasor> v = solve_linear(std::move(a), std::move(y));
        return v.at(index_.at(out));
    }

private:
    // Sum of the currents leaving each unknown node, capacitors open.
    std::vector<double> residual() const {
        std::vector<double> f(index_.size(), 0.0);
        const auto leave = [&](const std::string& node, double i) {
            const auto it = index_.find(node);
            if (it != index_.end()) f[it->second] += i;
        };
        const auto res = [&](const std::string& p, const std::string& q, double r) {
            const double i = (dc(p) - dc(q)) / std::max(r, 1.0);
            leave(p, i);
            leave(q, -i);
        };
        for (const El& e : net_) {
            if (e.kind == 'R') res(e.a, e.b, e.v);
            if (e.kind == 'P') {
                const double down = ohms_up(e, k_);
                res(e.w, e.b, down);
                if (e.w != e.a) res(e.w, e.a, e.v - down);
            }
            if (e.kind != 'T') continue;
            double ip, ig;
            triode(dc(e.a) - dc(e.w), dc(e.b) - dc(e.w), ip, ig);
            leave(e.b, ip);
            leave(e.a, ig);
            leave(e.w, -ip - ig);
        }
        // A leak that only lets a node held by capacitors alone have a voltage.
        for (const auto& [node, i] : index_) f[i] += x_[i] * 1e-12;
        return f;
    }
    void operating_point() {
        x_.assign(index_.size(), 0.0);
        for (int it = 0; it < 600; ++it) {
            const std::vector<double> f = residual();
            std::vector<std::vector<double>> j(x_.size(), std::vector<double>(x_.size()));
            for (std::size_t c = 0; c < x_.size(); ++c) {
                const double was = x_[c];
                x_[c] = was + 1e-6;
                const std::vector<double> g = residual();
                x_[c] = was;
                for (std::size_t r = 0; r < x_.size(); ++r) j[r][c] = (g[r] - f[r]) / 1e-6;
            }
            const std::vector<double> d = solve_linear(std::move(j), f);
            double worst = 0.0;
            for (std::size_t c = 0; c < x_.size(); ++c) {
                x_[c] -= std::clamp(d[c], -10.0, 10.0);
                worst = std::max(worst, std::fabs(d[c]));
            }
            converged_ = worst < 1e-7;
            if (converged_) return;
        }
    }

    Net net_;
    Knobs k_;
    std::map<std::string, double> dc_;
    std::map<std::string, std::size_t> index_;
    std::vector<double> x_;
    bool converged_ = false;
};

}  // namespace sonora::native::suites::amp_heads::crown_reference
