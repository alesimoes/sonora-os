// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Razor head against a netlist solver of this file's own (complex nodal
// analysis, its own operating point), not the player's:
// - every cell and the inverter: CircuitCell's small signal against it;
// - the tone stack of the parts list against the analytic three-pot response;
// - every control and switch moves what it should, and nothing else.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include "heads/heads.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/pentode.h"
#include "sonora/dsp/tone_stack.h"

namespace {

using namespace sonora;
using namespace sonora::dsp;
using sonora::native::amp::HeadKnob;
using sonora::native::amp::HeadSpec;
using sonora::native::amp::HeadSwitches;
using Cx = std::complex<double>;

int failures = 0;
void check(const char* what, double got, bool ok) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s: %g\n", what, got);
    }
}

struct Knobs {
    double pos[sonora::native::amp::kHeadKnobCount];
    Knobs() {
        for (double& p : pos) p = 0.5;
        (*this)[HeadKnob::Bright] = 0.0;
    }
    double& operator[](HeadKnob k) { return pos[static_cast<std::uint32_t>(k)]; }
};

template <class T>
std::vector<T> gauss(std::vector<std::vector<T>> a, std::vector<T> b) {
    const std::size_t n = b.size();
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t best = i;
        for (std::size_t r = i + 1; r < n; ++r)
            if (std::abs(a[r][i]) > std::abs(a[best][i])) best = r;
        std::swap(a[i], a[best]);
        std::swap(b[i], b[best]);
        for (std::size_t r = i + 1; r < n; ++r) {
            const T f = a[r][i] / a[i][i];
            for (std::size_t c = i; c < n; ++c) a[r][c] -= f * a[i][c];
            b[r] -= f * b[i];
        }
    }
    for (std::size_t i = n; i-- > 0;) {
        for (std::size_t c = i + 1; c < n; ++c) b[i] -= a[i][c] * b[c];
        b[i] /= a[i][i];
    }
    return b;
}

// Node admittances of the passive parts; s = 0 at DC.
template <class T>
void stamp_passive(const CircuitSpec& c, Knobs k, T s, std::vector<std::vector<T>>& y) {
    const auto two = [&y](Node a, Node b, T g) {
        y[a][a] += g;
        y[b][b] += g;
        y[a][b] -= g;
        y[b][a] -= g;
    };
    for (std::uint32_t i = 0; i < kMaxParts && c.part[i].kind != PartKind::End; ++i) {
        const Part& p = c.part[i];
        if (p.kind == PartKind::Resistor) two(p.a, p.b, T(1.0 / p.value.v));
        if (p.kind == PartKind::Capacitor) two(p.a, p.b, s * p.value.v);
        if (p.kind == PartKind::Pot) {
            double x = k.pos[p.control];
            if (p.taper == PotTaper::Log) x = tone_stack_log_taper(x);
            if (p.taper == PotTaper::ReverseLog) x = 1.0 - tone_stack_log_taper(1.0 - x);
            if (p.a != p.w) two(p.a, p.w, T(1.0 / std::max(1.0, (1.0 - x) * p.value.v)));
            if (p.w != p.b) two(p.w, p.b, T(1.0 / std::max(1.0, x * p.value.v)));
        }
    }
}

std::vector<double> operating_point(const CircuitSpec& c, const Knobs& k) {
    std::vector<double> v(kMaxNodes, 0.0);
    std::vector<bool> fixed(kMaxNodes, false);
    fixed[kGround] = fixed[kInput] = fixed[kFeedback] = true;
    for (std::uint32_t i = 0; i < kMaxParts && c.part[i].kind != PartKind::End; ++i)
        if (c.part[i].kind == PartKind::Supply) {
            fixed[c.part[i].a] = true;
            v[c.part[i].a] = c.part[i].value.v;
        }
    for (std::uint32_t t = 0; t < c.triodes; ++t) {
        v[c.triode[t].plate] = 250.0;
        v[c.triode[t].cathode] = 2.0;
    }
    for (int it = 0; it < 2000; ++it) {
        std::vector<std::vector<double>> j(kMaxNodes, std::vector<double>(kMaxNodes, 0.0));
        stamp_passive<double>(c, k, 0.0, j);
        std::vector<double> f(kMaxNodes, 0.0);
        for (std::size_t r = 0; r < kMaxNodes; ++r) {
            j[r][r] += 1e-12;
            for (std::size_t n = 0; n < kMaxNodes; ++n) f[r] += j[r][n] * v[n];
        }
        for (std::uint32_t t = 0; t < c.triodes; ++t) {
            const TriodeAt& q = c.triode[t];
            const TriodeCurrents i = triode_currents(TriodeLaw::Dempwolf, q.device, v[q.grid] - v[q.cathode],
                                                     v[q.plate] - v[q.cathode]);
            f[q.plate] += i.ip;
            f[q.grid] += i.ig;
            f[q.cathode] -= i.ip + i.ig;
            const auto row = [&](Node r, double sign, double dvg, double dvp) {
                j[r][q.grid] += sign * dvg;
                j[r][q.plate] += sign * dvp;
                j[r][q.cathode] -= sign * (dvg + dvp);
            };
            row(q.plate, 1, i.dip_dvgk, i.dip_dvpk);
            row(q.grid, 1, i.dig_dvgk, 0);
            row(q.cathode, -1, i.dip_dvgk + i.dig_dvgk, i.dip_dvpk);
        }
        for (std::size_t r = 0; r < kMaxNodes; ++r) {
            if (!fixed[r]) continue;
            j[r].assign(kMaxNodes, 0.0);
            j[r][r] = 1.0;
            f[r] = 0.0;
        }
        const std::vector<double> d = gauss(j, f);
        double worst = 0.0;
        for (double x : d) worst = std::max(worst, std::abs(x));
        const double scale = worst > 10.0 ? 10.0 / worst : 1.0;
        for (std::size_t n = 0; n < kMaxNodes; ++n) v[n] -= scale * d[n];
        if (worst < 1e-9) return v;
    }
    check("operating point did not converge", 0.0, false);
    return v;
}

// Every node's voltage for 1 V at `source` (kInput or kFeedback).
std::vector<Cx> ac(const CircuitSpec& c, const Knobs& k, double hz, Node source = kInput) {
    const std::vector<double> dc = operating_point(c, k);
    const Cx s(0.0, 2.0 * 3.14159265358979323846 * hz);
    std::vector<std::vector<Cx>> y(kMaxNodes, std::vector<Cx>(kMaxNodes, 0.0));
    stamp_passive<Cx>(c, k, s, y);
    for (std::uint32_t t = 0; t < c.triodes; ++t) {
        const TriodeAt& q = c.triode[t];
        const TriodeCurrents i = triode_currents(TriodeLaw::Dempwolf, q.device, dc[q.grid] - dc[q.cathode],
                                                 dc[q.plate] - dc[q.cathode]);
        const auto row = [&](Node r, double dvg, double dvp) {
            y[r][q.grid] += dvg;
            y[r][q.plate] += dvp;
            y[r][q.cathode] -= dvg + dvp;
        };
        row(q.plate, i.dip_dvgk, i.dip_dvpk);
        row(q.grid, i.dig_dvgk, 0);
        row(q.cathode, -(i.dip_dvgk + i.dig_dvgk), -i.dip_dvpk);
        const Cx cgp = s * q.device.c_gp;
        y[q.grid][q.grid] += cgp;
        y[q.plate][q.plate] += cgp;
        y[q.grid][q.plate] -= cgp;
        y[q.plate][q.grid] -= cgp;
    }
    std::vector<Cx> b(kMaxNodes, 0.0);
    std::vector<bool> fixed(kMaxNodes, false);
    fixed[kGround] = fixed[kInput] = fixed[kFeedback] = true;
    for (std::uint32_t i = 0; i < kMaxParts && c.part[i].kind != PartKind::End; ++i)
        if (c.part[i].kind == PartKind::Supply) fixed[c.part[i].a] = true;
    for (std::size_t r = 0; r < kMaxNodes; ++r) {
        y[r][r] += 1e-12;
        if (!fixed[r]) continue;
        y[r].assign(kMaxNodes, 0.0);
        y[r][r] = 1.0;
    }
    b[source] = 1.0;
    return gauss(y, b);
}

double db(Cx x) { return 20.0 * std::log10(std::abs(x) + 1e-30); }

HeadSpec head(bool lead, bool crunch = true) {
    HeadSwitches s;
    s.channel = lead ? 1 : 0;
    s.crunch = crunch;
    return sonora::native::amp::razor(s);
}

// Guitar in to the driver's plate, dB.
double preamp(const HeadSpec& h, const Knobs& k, double hz) {
    double sum = 0.0;
    for (std::uint32_t i = 0; i < h.cells; ++i) sum += db(ac(h.cell[i], k, hz)[h.cell[i].output[0]]);
    return sum;
}

// The feedback tap to the inverter's two plates, dB.
double loop(const Knobs& k, double hz) {
    const HeadSpec h = head(true);
    const std::vector<Cx> v = ac(h.inverter, k, hz, kFeedback);
    return db(v[h.inverter.output[0]] - v[h.inverter.output[1]]);
}

void cells_match_the_player() {
    for (const bool lead : {false, true}) {
        const HeadSpec h = head(lead);
        Knobs k;
        double rest = 0.0;
        for (std::uint32_t i = 0; i <= h.cells; ++i) {
            const CircuitSpec& c = i < h.cells ? h.cell[i] : h.inverter;
            CircuitCell cell;
            const char* error = "";
            const bool ok = cell.prepare(c, 192000.0, rest, k.pos, sonora::native::amp::kHeadKnobCount, &error);
            check(error, i, ok);
            if (!ok) return;
            const std::vector<double> dc = operating_point(c, k);
            for (std::uint32_t o = 0; o < c.outputs; ++o) {
                check(c.name, cell.rest_voltage(c.output[o]),
                      std::abs(cell.rest_voltage(c.output[o]) - dc[c.output[o]]) <=
                          0.01 * std::abs(dc[c.output[o]]) + 0.05);
                for (double hz = 20.0; hz <= 10000.0; hz *= 2.0) {
                    const double diff = db(cell.small_signal(hz, o)) - db(ac(c, k, hz)[c.output[o]]);
                    check(c.name, diff, std::abs(diff) <= 0.2);
                }
            }
            rest = dc[c.output[0]];
        }
    }
}

// The stack's own parts, driven by an ideal source and unloaded, against the
// analytic response of the same network.
void stack_matches_the_analytic_response() {
    const HeadSpec h = head(true);
    const CircuitSpec& whole = h.cell[6];
    Node in = 0;
    for (std::uint32_t i = 0; whole.part[i].kind != PartKind::End; ++i)
        if (whole.part[i].kind == PartKind::Capacitor && whole.part[i].value.v == 570e-12) in = whole.part[i].a;
    CircuitSpec stack;
    std::uint32_t n = 0;
    Node out = 0;
    for (std::uint32_t i = 0; whole.part[i].kind != PartKind::End; ++i) {
        Part p = whole.part[i];
        const bool knob = p.kind == PartKind::Pot &&
                          (p.control == at(HeadKnob::Treble) || p.control == at(HeadKnob::Bass) ||
                           p.control == at(HeadKnob::Middle));
        const bool fixed = (p.kind == PartKind::Capacitor && (p.value.v == 570e-12 || p.value.v == 22e-9) &&
                            p.value.origin == Origin::Sourced && p.b != 0 && p.a != 0 &&
                            (p.a == in || p.value.v == 22e-9)) ||
                           (p.kind == PartKind::Resistor && p.a == in && p.value.v == 47e3);
        // The driver's output capacitor is 22n too, but the source's side of it is assumed.
        if (!knob && !fixed) continue;
        if (knob && p.control == at(HeadKnob::Treble)) out = p.w;
        if (p.a == in) p.a = kInput;
        stack.part[n++] = p;
    }
    check("stack parts found", n, n == 7);
    const ToneStackCircuit want{250e3, 1e6, 50e3, 47e3, 570e-12, 22e-9, 22e-9};
    for (const double t : {0.0, 0.5, 1.0})
        for (const double b : {0.0, 0.5, 1.0})
            for (const double m : {0.0, 0.5, 1.0}) {
                Knobs k;
                k[HeadKnob::Treble] = t;
                k[HeadKnob::Bass] = b;
                k[HeadKnob::Middle] = m;
                for (double hz = 40.0; hz <= 10000.0; hz *= 2.5) {
                    const double a = db(ac(stack, k, hz)[out]);
                    const double e = db(tone_stack_response(want, t, tone_stack_log_taper(b), m, hz));
                    // Below -40 dB a pot's 1 ohm end stop shows.
                    check("tone stack", a - e, std::abs(a - e) <= 0.1 || e < -40.0);
                }
            }
}

double moved(bool lead, HeadKnob knob, double from, double to, double hz, const Knobs& base = {}) {
    const HeadSpec h = head(lead);
    Knobs a = base, b = base;
    a[knob] = from;
    b[knob] = to;
    return preamp(h, b, hz) - preamp(h, a, hz);
}

void every_control_does_its_work() {
    double d = moved(false, HeadKnob::Gain, 0.2, 0.8, 1000);
    check("rhythm gain", d, d > 12);
    d = moved(true, HeadKnob::Gain2, 0.2, 0.8, 1000);
    check("lead gain", d, d > 12);
    d = moved(false, HeadKnob::Master, 0.2, 0.8, 1000);
    check("rhythm post", d, d > 12);
    d = moved(true, HeadKnob::Master2, 0.2, 0.8, 1000);
    check("lead post", d, d > 12);
    d = moved(true, HeadKnob::Bass, 0.0, 1.0, 80);
    check("bass", d, d > 2);
    d = moved(true, HeadKnob::Middle, 0.0, 1.0, 600);
    check("middle", d, d > 2);
    d = moved(true, HeadKnob::Treble, 0.0, 1.0, 5000);
    check("treble", d, d > 2);
    Knobs low;
    low[HeadKnob::Gain] = 0.3;
    d = moved(false, HeadKnob::Bright, 0.0, 1.0, 4000, low);
    check("bright", d, d > 6);

    const Knobs k;
    d = preamp(head(false, true), k, 1000) - preamp(head(false, false), k, 1000);
    check("crunch", d, d > 6);
    d = preamp(head(true), k, 1000) - preamp(head(false, false), k, 1000);
    check("lead over clean rhythm", d, d > 6);

    // The other channel's controls and the rhythm switches are not in circuit.
    for (const HeadKnob other : {HeadKnob::Gain, HeadKnob::Master, HeadKnob::Bright}) {
        d = moved(true, other, 0.0, 1.0, 1000);
        check("rhythm control heard on lead", d, std::abs(d) < 1e-9);
    }
    for (const HeadKnob other : {HeadKnob::Gain2, HeadKnob::Master2}) {
        d = moved(false, other, 0.0, 1.0, 1000);
        check("lead control heard on rhythm", d, std::abs(d) < 1e-9);
    }
    d = preamp(head(true, true), k, 100) - preamp(head(true, false), k, 100);
    check("crunch heard on lead", d, std::abs(d) < 1e-9);

    // Presence and resonance take feedback away, which is the boost.
    Knobs off, on;
    off[HeadKnob::Presence] = 0.0;
    on[HeadKnob::Presence] = 1.0;
    d = loop(off, 5000) - loop(on, 5000);
    check("presence", d, d > 6);
    off = on = Knobs{};
    off[HeadKnob::Depth] = 0.0;
    on[HeadKnob::Depth] = 1.0;
    d = loop(off, 80) - loop(on, 80);
    check("resonance", d, d > 6);
    d = loop(off, 5000) - loop(on, 5000);
    check("resonance heard in the treble", d, std::abs(d) < 1.0);
}

// The loop hangs on the tail through a capacitor: all the tail's current goes
// down the 4.7k, wherever presence and resonance stand.
void loop_carries_no_tail_current() {
    constexpr Node j = 9, m = 10;
    const HeadSpec h = head(true);
    for (const double pos : {0.0, 1.0}) {
        Knobs k;
        k[HeadKnob::Presence] = k[HeadKnob::Depth] = pos;
        const std::vector<double> v = operating_point(h.inverter, k);
        const double tail = (v[j] - v[m]) / 10e3, below = v[m] / 4.7e3;
        check("tail current lost to the loop, A", tail - below, tail > 0 && std::abs(tail - below) < 1e-3 * tail);
    }
}

void power_tubes_idle() {
    const PowerStageSpec p = head(true).power;
    const double ip = pentode_currents(p.device, p.bias_v.v, p.rail.screen_idle_v.v, p.rail.idle_v.v).ip;
    check("idle current per tube, A", ip, ip > 0.02 && ip < 0.05);
}

// The facts file says how many parts are guesses; a new one must be said.
void guesses_are_counted() {
    int most = 0;
    for (const bool lead : {false, true}) {
        const HeadSpec h = head(lead);
        int n = 0;
        for (std::uint32_t i = 0; i <= h.cells; ++i) {
            const CircuitSpec& c = i < h.cells ? h.cell[i] : h.inverter;
            for (std::uint32_t j = 0; j < kMaxParts && c.part[j].kind != PartKind::End; ++j)
                n += c.part[j].value.origin == Origin::Assumed;
        }
        most = std::max(most, n);
    }
    check("assumed parts", most, most == 13);
}

}  // namespace

int main() {
    stack_matches_the_analytic_response();
    every_control_does_its_work();
    power_tubes_idle();
    loop_carries_no_tail_current();
    guesses_are_counted();
    cells_match_the_player();
    std::printf("razor head: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
