// SPDX-License-Identifier: GPL-3.0-or-later
//
// Brass (heads/brass.cpp) against a second solution of its circuit: the
// netlists of heads/brass_reference.h, typed again from note section 2 and
// solved there. They share nothing with CircuitCell but the triode law. Then
// every control of the panel, the tone stack against the closed form, and the
// sign of the feedback loop.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "heads/brass_reference.h"
#include "heads/loaded_spec.h"
#include "sonora/dsp/circuit_cell.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/tone_stack.h"

namespace {

using namespace sonora;
using namespace sonora::native::amp;
using namespace sonora::native::suites::amp_heads::brass_reference;
constexpr std::uint32_t kBrassRow = 1;  // of kHeads

int failures = 0;
void expect(bool ok, const char* what, double value) {
    if (ok) return;
    ++failures;
    std::fprintf(stderr, "FAIL %s (%.6g)\n", what, value);
}
double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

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
