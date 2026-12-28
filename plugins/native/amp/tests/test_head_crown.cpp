// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Crown head against a second reading of its drawing (note section 3):
// the netlist below is typed again, by node name, and solved by the small
// nodal solver here, with its own copy of the triode law. CircuitCell playing
// crown_head()'s parts list must agree with it: operating point, small signal
// of every stage with every control moved, the tone stack against the analytic
// response, the feedback path, and the sign of the loop through the power
// stage. What the two share: the log taper's law and the pot's two resistors.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "heads/loaded_spec.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/power_stage.h"
#include "sonora/dsp/tone_stack.h"

namespace {

using namespace sonora;
using native::amp::HeadKnob;
using Phasor = std::complex<double>;
using Knobs = std::array<double, native::amp::kHeadKnobCount>;

constexpr double kPi = 3.14159265358979323846;
constexpr double kRate = 192000.0;
constexpr std::uint32_t kCrownRow = 2;  // of kHeads
constexpr double kFreqs[] = {20, 100, 500, 1000, 5000, 10000};

int failures = 0;
void check(bool ok, const std::string& what, double got) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s: %g\n", what.c_str(), got);
}

// --- the netlist -----------------------------------------------------------

struct El {
    char kind;            // R, C, P (pot), V (supply), T (triode: a grid, b plate, w cathode)
    std::string a, b, w;  // P: a the end at 10, b the end at 0, w the wiper
    double v = 0.0;
    HeadKnob knob = HeadKnob::Count;
    bool log = false;
};
using Net = std::vector<El>;
El R(const char* a, const char* b, double v) { return {'R', a, b, "", v}; }
El C(const char* a, const char* b, double v) { return {'C', a, b, "", v}; }
El V(const char* a, double v) { return {'V', a, "", "", v}; }
El P(const char* a, const char* w, const char* b, double v, HeadKnob k, bool log) {
    return {'P', a, b, w, v, k, log};
}
El T(const char* g, const char* p, const char* k) { return {'T', g, p, k}; }

Net input_net() {
    return {R("in", "gnd", 1e6), R("in", "g1", 68e3), V("b1", 325), R("b1", "p1", 100e3), R("k1", "gnd", 2700),
            C("k1", "gnd", 0.68e-6), T("g1", "p1", "k1"),
            C("p1", "c1", 22e-9), R("c1", "top", 470e3), C("c1", "top", 470e-12),
            P("top", "wip", "gnd", 1e6, HeadKnob::Gain, true), C("top", "wip", 1e-9)};
}
Net cold_net() {
    return {C("in", "c1", 22e-9), R("c1", "top", 470e3), C("c1", "top", 470e-12),
            P("top", "g2", "gnd", 1e6, HeadKnob::Gain, true), C("top", "g2", 1e-9), V("b1", 325),
            R("b1", "p2", 100e3), R("k2", "gnd", 10e3), T("g2", "p2", "k2"),
            C("p2", "c2", 22e-9), R("c2", "n3", 470e3), C("c2", "n3", 470e-12), R("n3", "gnd", 470e3)};
}
// The stack and the master, from whatever drives "src" to the master's wiper.
Net stack_net(const char* src) {
    return {R(src, "slope", 33e3), C(src, "ct", 500e-12), P("ct", "tw", "lo", 250e3, HeadKnob::Treble, false),
            C("slope", "lo", 22e-9), P("lo", "lo", "be", 1e6, HeadKnob::Bass, true), C("slope", "mw", 22e-9),
            P("be", "mw", "gnd", 25e3, HeadKnob::Middle, false)};
}
Net follower_net() {
    Net n = {C("in", "c2", 22e-9), R("c2", "g3", 470e3), C("c2", "g3", 470e-12), R("g3", "gnd", 470e3),
             V("b2", 300), R("b2", "p3", 100e3), R("k3", "gnd", 820), R("f", "gnd", 100e3),
             T("g3", "p3", "k3"), T("p3", "b2", "f"),
             P("tw", "mv", "gnd", 1e6, HeadKnob::Master, true), C("mv", "gl", 22e-9), R("gl", "gnd", 1e6)};
    const Net stack = stack_net("f");
    n.insert(n.end(), stack.begin(), stack.end());
    return n;
}
Net inverter_net() {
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
void triode(double vgk, double vpk, double& ip, double& ig) {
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
std::vector<S> solve_linear(std::vector<std::vector<S>> a, std::vector<S> y) {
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
        const Phasor s(0.0, 2 * kPi * hz);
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
            if (worst < 1e-7) return;
        }
        check(false, "reference operating point did not converge", 0);
    }

    Net net_;
    Knobs k_;
    std::map<std::string, double> dc_;
    std::map<std::string, std::size_t> index_;
    std::vector<double> x_;
};

// --- the model against it --------------------------------------------------

struct Stage {
    const char* name;
    Net (*net)();
    std::vector<const char*> out;
};
const std::vector<Stage>& stages() {
    static const std::vector<Stage> s = {{"input", input_net, {"p1"}},
                                         {"cold", cold_net, {"p2"}},
                                         {"follower", follower_net, {"f"}},
                                         {"inverter", inverter_net, {"pa", "pb"}}};
    return s;
}

const dsp::CircuitSpec& spec_of(const native::amp::HeadSpec& h, std::size_t stage) {
    return stage < h.cells ? h.cell[stage] : h.inverter;
}

struct Chain {
    std::vector<dsp::CircuitCell> cell{4};
    std::vector<Solver> ref;
    bool ok = true;
    Chain(const native::amp::HeadSpec& h, const Knobs& k) {
        double rest = 0.0;
        for (std::size_t i = 0; i < stages().size(); ++i) {
            ref.emplace_back(stages()[i].net(), k, rest);
            const char* error = "";
            const bool made = cell[i].prepare(spec_of(h, i), kRate, rest, k.data(),
                                              native::amp::kHeadKnobCount, &error);
            check(made, std::string(stages()[i].name) + " does not solve: " + error, 0);
            ok = ok && made;
            rest = ref[i].dc(stages()[i].out[0]);
        }
    }
};

Knobs noon() {
    Knobs k;
    k.fill(0.5);
    return k;
}
double db(Phasor v) { return 20 * std::log10(std::max(std::abs(v), 1e-12)); }

void operating_points(const native::amp::HeadSpec& h) {
    Chain c(h, noon());
    if (!c.ok) return;
    for (std::size_t i = 0; i < stages().size(); ++i) {
        const dsp::CircuitSpec& spec = spec_of(h, i);
        std::uint32_t valve = 0;
        for (const El& e : stages()[i].net()) {
            if (e.kind != 'T') continue;
            if (valve >= spec.triodes) break;
            const dsp::TriodeAt& at = spec.triode[valve++];
            const std::pair<dsp::Node, std::string> nodes[] = {{at.grid, e.a}, {at.plate, e.b}, {at.cathode, e.w}};
            for (const auto& [node, name] : nodes) {
                const double want = c.ref[i].dc(name), got = c.cell[i].rest_voltage(node);
                check(std::fabs(got - want) <= std::max(0.01 * std::fabs(want), 0.01),
                      std::string(stages()[i].name) + " rest volts at " + name, got - want);
            }
        }
        check(valve == spec.triodes, std::string(stages()[i].name) + " has another number of valves", valve);
    }
    // What the drawing prints, within ADR-0417's 15 %. The second stage's
    // plate is left out: see crown_head.cpp.
    const struct {
        std::size_t stage;
        const char* node;
        double volts;
    } printed[] = {{0, "p1", 250}, {0, "k1", 2}, {1, "k2", 3}, {2, "f", 170}};
    for (const auto& p : printed)
        check(std::fabs(c.ref[p.stage].dc(p.node) / p.volts - 1.0) <= 0.15,
              std::string("printed volts at ") + p.node, c.ref[p.stage].dc(p.node));
}

void compare(const native::amp::HeadSpec& h, const Knobs& k, const std::string& at) {
    Chain c(h, k);
    if (!c.ok) return;
    for (std::size_t i = 0; i < stages().size(); ++i)
        for (std::uint32_t o = 0; o < stages()[i].out.size(); ++o)
            for (const double f : kFreqs) {
                const double diff = db(c.cell[i].small_signal(f, o)) - db(c.ref[i].ac(f, stages()[i].out[o]));
                check(std::fabs(diff) <= 0.2,
                      std::string(stages()[i].name) + " " + at + " at " + std::to_string(f) + " Hz, dB", diff);
            }
}

// Every control of the panel: the model follows the netlist at three positions
// and the control does something. Presence is in the loop: feedback_path().
void controls(const native::amp::HeadSpec& h) {
    const std::pair<HeadKnob, const char*> panel[] = {{HeadKnob::Gain, "gain"},     {HeadKnob::Master, "master"},
                                                      {HeadKnob::Bass, "bass"},     {HeadKnob::Middle, "middle"},
                                                      {HeadKnob::Treble, "treble"}, {HeadKnob::Presence, "presence"}};
    for (const auto& [knob, name] : panel) {
        const auto i = static_cast<std::size_t>(knob);
        for (const double pos : {0.05, 0.5, 1.0}) {
            Knobs k = noon();
            k[i] = pos;
            compare(h, k, std::string(name) + " " + std::to_string(pos));
        }
        if (knob == HeadKnob::Presence) continue;
        Knobs low = noon(), high = noon();
        low[i] = 0.05;
        high[i] = 1.0;
        Chain a(h, low), b(h, high);
        if (!a.ok || !b.ok) continue;
        double most = 0.0;
        for (std::size_t s = 0; s < stages().size(); ++s)
            for (const double f : kFreqs)
                most = std::max(most, std::fabs(db(a.cell[s].small_signal(f, 0)) - db(b.cell[s].small_signal(f, 0))));
        check(most > 3.0, std::string(name) + " moves nothing, dB", most);
    }
    // And no other knob of the engine reaches this head.
    Knobs other = noon();
    for (std::uint32_t i = 0; i < native::amp::kHeadKnobCount; ++i) {
        bool mine = false;
        for (const auto& p : panel) mine = mine || static_cast<std::uint32_t>(p.first) == i;
        if (!mine) other[i] = 1.0;
    }
    Chain a(h, noon()), b(h, other);
    if (!a.ok || !b.ok) return;
    for (std::size_t s = 0; s < stages().size(); ++s)
        for (const double f : kFreqs)
            check(a.cell[s].small_signal(f, 0) == b.cell[s].small_signal(f, 0),
                  "a knob not on the panel changes " + std::string(stages()[s].name), f);
}

// The stack alone, ideal source and no load: the netlist above against Yeh
// and Smith's transfer function, which shares nothing with either solver.
void tone_stack() {
    const dsp::ToneStackCircuit drawing{250e3, 1e6, 25e3, 33e3, 500e-12, 22e-9, 22e-9};
    for (const double t : {0.05, 0.5, 1.0})
        for (const double l : {0.05, 0.5, 1.0})
            for (const double m : {0.05, 0.5, 1.0}) {
                Knobs k = noon();
                k[static_cast<std::size_t>(HeadKnob::Treble)] = t;
                k[static_cast<std::size_t>(HeadKnob::Bass)] = l;
                k[static_cast<std::size_t>(HeadKnob::Middle)] = m;
                const Solver s(stack_net("in"), k, 0.0);
                for (const double f : kFreqs) {
                    const double diff = db(s.ac(f, "tw")) - db(dsp::tone_stack_response(
                                                               drawing, t, dsp::tone_stack_log_taper(l), m, f));
                    check(std::fabs(diff) <= 0.1, "tone stack at " + std::to_string(f) + " Hz, dB", diff);
                }
            }
}

// The single bin at `hz` of 0.1 s after 0.3 s of settling, over the source's.
template <class Tick>
Phasor measure(double hz, double amplitude, Tick tick) {
    const int settle = static_cast<int>(0.3 * kRate), n = static_cast<int>(0.1 * kRate);
    Phasor sum;
    for (int i = 0; i < settle + n; ++i) {
        const double w = 2 * kPi * hz * i / kRate;
        const double y = tick(amplitude * std::sin(w));
        if (i >= settle) sum += y * std::exp(Phasor(0.0, -w));
    }
    return sum * Phasor(0.0, 2.0 / n) / amplitude;
}

// Feedback tap to the driven plate, sample by sample: what presence shapes.
void feedback_path(const native::amp::HeadSpec& h) {
    double treble[2] = {};
    int which = 0;
    for (const double presence : {0.05, 1.0}) {
        Knobs k = noon();
        k[static_cast<std::size_t>(HeadKnob::Presence)] = presence;
        Chain c(h, k);
        if (!c.ok) return;
        const double rest = c.ref[2].dc("f"), rest_out = c.ref[3].dc("pa");
        for (const double f : {100.0, 1000.0, 5000.0}) {
            c.cell[3].reset();
            const Phasor got = measure(f, 0.05, [&](double fb) {
                double out[dsp::kMaxOutputs] = {};
                c.cell[3].solve(rest, fb, out);
                c.cell[3].commit();
                return out[0] - rest_out;
            });
            const double diff = db(got) - db(c.ref[3].ac(f, "pa", "fb"));
            check(std::fabs(diff) <= 0.3, "feedback path at " + std::to_string(f) + " Hz, dB", diff);
            if (f == 5000.0) treble[which++] = db(got);
        }
    }
    check(treble[0] - treble[1] > 6.0, "presence takes too little treble out of the loop, dB",
          treble[0] - treble[1]);
}

// The power stage rests where a fixed-bias pair does, and its tap fed back
// opposes the input: a loop of the wrong sign would oscillate.
void power() {
    const char* why = "";
    const native::amp::HeadSpec h = native::suites::amp_heads::matched_head(kCrownRow, {}, &why);
    if (h.cells == 0) {
        check(false, std::string("power stage: ") + why, 0);
        return;
    }
    Chain c(h, noon());
    if (!c.ok) return;
    const double rest = c.ref[2].dc("f");
    dsp::PowerStage stage;
    const char* error = "";
    if (!stage.prepare(h.power, kRate, c.ref[3].dc("pa"), c.ref[3].dc("pb"), &error)) {
        check(false, std::string("power stage: ") + error, 0);
        return;
    }
    const double idle = stage.rest_current_per_tube();
    check(idle > 0.015 && idle < 0.055, "idle current of one power valve, A", idle);
    c.cell[3].reset();
    const Phasor loop = measure(400.0, 0.05, [&](double fb) {
        double out[dsp::kMaxOutputs] = {};
        c.cell[3].solve(rest, fb, out);
        c.cell[3].commit();
        const double load = stage.solve(out[0], out[1]);
        stage.commit();
        return load;
    });
    const double gain = (h.power.feedback_tap.v * loop).real();
    check(gain < 0.0, "the feedback loop's sign", gain);
}

// Only the preamp and inverter supplies and the capacitor between the plates
// are guesses among the parts of the cells.
void origins(const native::amp::HeadSpec& h) {
    int assumed = 0;
    for (std::size_t i = 0; i < stages().size(); ++i)
        for (const dsp::Part& p : spec_of(h, i).part) {
            if (p.kind == dsp::PartKind::End) break;
            assumed += p.value.origin == dsp::Origin::Assumed;
        }
    check(assumed == 4, "assumed parts in the cells", assumed);
}

}  // namespace

int main() {
    const native::amp::HeadSpec h = native::amp::crown_head({});
    check(h.cells == 3, "cells", h.cells);
    if (h.cells != 3) return 1;
    origins(h);
    tone_stack();
    operating_points(h);
    controls(h);
    feedback_path(h);
    power();
    std::printf("crown head: %d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
