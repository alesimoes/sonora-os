// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Ember head's own circuit (heads/ember.cpp): every stage rests and
// amplifies, every control of its panel does what its name says, and the two
// output powers differ. Every value of this head is assumed, so nothing here
// holds it against the real unit: these are checks of our parts list.
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>

#include "heads/loaded_spec.h"
#include "sonora/dsp/circuit_cell.h"

namespace {

using namespace sonora;
using native::amp::HeadKnob;
using native::amp::HeadSpec;
using native::amp::HeadSwitches;

constexpr double kRate = 192000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr std::uint32_t kInverter = 4;  // after the four cells
constexpr std::uint32_t kEmberRow = 7;  // of kHeads

int failures = 0;

void check(bool ok, const char* what, double got) {
    std::printf("%s %s: %g\n", ok ? "ok  " : "FAIL", what, got);
    if (!ok) ++failures;
}

struct Preamp {
    HeadSpec spec;
    dsp::CircuitCell stage[kInverter + 1];
    double knobs[native::amp::kHeadKnobCount];
    double rest_a = 0.0, rest_b = 0.0;

    bool prepare() {
        spec = native::amp::ember({});
        for (double& k : knobs) k = 0.5;
        double input_v = 0.0;
        for (std::uint32_t i = 0; i <= kInverter; ++i) {
            const dsp::CircuitSpec& c = i == kInverter ? spec.inverter : spec.cell[i];
            const char* error = "";
            if (!stage[i].prepare(c, kRate, input_v, knobs, native::amp::kHeadKnobCount, &error)) {
                std::printf("FAIL %s does not prepare: %s\n", c.name, error);
                ++failures;
                return false;
            }
            input_v = stage[i].rest_voltage(c.output[0]);
        }
        rest_a = stage[kInverter].rest_voltage(spec.inverter.output[0]);
        rest_b = stage[kInverter].rest_voltage(spec.inverter.output[1]);
        return true;
    }
    void turn(HeadKnob knob, double pos) {
        knobs[native::amp::at(knob)] = pos;
        for (auto& s : stage) s.set_controls(knobs);
    }
    double db(std::uint32_t i, double hz) const {
        std::complex<double> h = stage[i].small_signal(hz, 0);
        if (i == kInverter) h -= stage[i].small_signal(hz, 1);
        return 20.0 * std::log10(std::abs(h) + 1e-12);
    }
    // What the knob does in the cell that holds it, from `low` to `high`.
    double travel(HeadKnob knob, std::uint32_t i, double hz, double low, double high) {
        turn(knob, low);
        const double a = db(i, hz);
        turn(knob, high);
        const double b = db(i, hz);
        turn(knob, 0.5);
        return b - a;
    }
};

void parts_are_all_assumed() {
    const HeadSpec h = native::amp::ember({});
    int parts = 0, claimed = 0;
    const auto count = [&](const dsp::CircuitSpec& c) {
        for (const dsp::Part& p : c.part) {
            if (p.kind == dsp::PartKind::End) break;
            ++parts;
            claimed += p.value.origin != dsp::Origin::Assumed;
        }
    };
    for (std::uint32_t i = 0; i < h.cells; ++i) count(h.cell[i]);
    count(h.inverter);
    check(h.cells == 4, "gain stages", h.cells);
    check(parts == 65, "parts in cells and inverter", parts);
    check(claimed == 0, "parts claiming a source", claimed);
}

// Each cell ends in a copy of the next one's network (circuit_cell.h). Its
// parts are the next cell's first ones, a pot taken whole: a value changed on
// one side only loads a plate with a network the head has not got.
void load_copies_match() {
    const HeadSpec h = native::amp::ember({});
    for (std::uint32_t i = 0; i < h.cells; ++i) {
        const dsp::CircuitSpec& c = h.cell[i];
        const dsp::CircuitSpec& next = i + 1 < h.cells ? h.cell[i + 1] : h.inverter;
        std::uint32_t parts = 0, apart = 0;
        while (parts < dsp::kMaxParts && c.part[parts].kind != dsp::PartKind::End) ++parts;
        for (std::uint32_t j = 0; j < c.load_parts; ++j)
            apart += c.part[parts - c.load_parts + j].value.v != next.part[j].value.v;
        check(apart == 0, "load copy, values unlike the next cell's", apart);
    }
}

void stages_rest_and_amplify(Preamp& amp) {
    static const double kLeastDb[kInverter] = {26.0, 6.0, 9.0, 26.0};
    for (std::uint32_t i = 0; i < kInverter; ++i) {
        const dsp::CircuitSpec& c = amp.spec.cell[i];
        const double vp = amp.stage[i].rest_voltage(c.triode[0].plate);
        const double vk = amp.stage[i].rest_voltage(c.triode[0].cathode);
        check(vp > 100.0 && vp < 262.0, "plate at rest, V", vp);
        check(vk > 0.4 && vk < 10.0, "cathode at rest, V", vk);
        check(amp.db(i, 1000.0) > kLeastDb[i], "stage gain at 1 kHz, dB", amp.db(i, 1000.0));
    }
    check(amp.rest_a > 150.0 && amp.rest_a < 275.0, "inverter plate A, V", amp.rest_a);
    check(amp.rest_b > 150.0 && amp.rest_b < 275.0, "inverter plate B, V", amp.rest_b);
    const std::complex<double> a = amp.stage[kInverter].small_signal(1000.0, 0);
    const std::complex<double> b = amp.stage[kInverter].small_signal(1000.0, 1);
    const double unbalance = std::abs(a + b) / std::abs(a - b);
    check(unbalance < 0.25, "inverter plates, common over differential", unbalance);
}

void controls_work(Preamp& amp) {
    const double gain = amp.travel(HeadKnob::Gain, 1, 1000.0, 0.3, 1.0);
    const double master = amp.travel(HeadKnob::Master, kInverter, 1000.0, 0.3, 1.0);
    const double bass = amp.travel(HeadKnob::Bass, kInverter, 60.0, 0.0, 1.0);
    const double middle = amp.travel(HeadKnob::Middle, kInverter, 600.0, 0.0, 1.0);
    const double treble = amp.travel(HeadKnob::Treble, kInverter, 6000.0, 0.0, 1.0);
    check(gain > 12.0, "gain, 3 to 10, dB", gain);
    check(master > 12.0, "master, 3 to 10, dB", master);
    check(bass > 6.0, "bass at 60 Hz, 0 to 10, dB", bass);
    check(middle > 3.0, "middle at 600 Hz, 0 to 10, dB", middle);
    check(treble > 8.0, "treble at 6 kHz, 0 to 10, dB", treble);
}

// Gain and master full, a hot pickup: the solver must hold.
void stages_hold_when_driven(Preamp& amp) {
    amp.turn(HeadKnob::Gain, 1.0);
    amp.turn(HeadKnob::Master, 1.0);
    bool finite = true;
    for (std::uint32_t n = 0; n < 9600; ++n) {
        double v = 0.5 * std::sin(2.0 * kPi * 220.0 * n / kRate);
        for (std::uint32_t i = 0; i <= kInverter; ++i) {
            double out[dsp::kMaxOutputs] = {};
            amp.stage[i].solve(v, 0.0, out);
            amp.stage[i].commit();
            v = out[0];
            finite = finite && std::isfinite(v);
        }
    }
    std::uint64_t restarts = 0;
    for (const auto& s : amp.stage) restarts += s.restarts();
    check(finite, "driven preamp stays finite", finite);
    check(restarts == 0, "driven preamp restarts", static_cast<double>(restarts));
}

struct Output {
    double rail = 0.0, rms = 0.0, idle_amps = 0.0;
};

// The power valves driven past clipping, 40 V peak on each plate.
Output play(bool half, double rest_a, double rest_b) {
    HeadSwitches s;
    s.half_power = half;
    dsp::PowerStage stage;
    const char* error = "";
    Output o;
    const HeadSpec loaded = native::suites::amp_heads::matched_head(kEmberRow, s, &error);
    if (loaded.cells == 0 || !stage.prepare(loaded.power, kRate, rest_a, rest_b, &error)) {
        std::printf("FAIL power stage does not prepare: %s\n", error);
        ++failures;
        return o;
    }
    o.rail = stage.rail_voltage();
    o.idle_amps = stage.rest_current_per_tube();
    double sum = 0.0;
    constexpr std::uint32_t kSamples = 38400, kFrom = 19200;
    for (std::uint32_t n = 0; n < kSamples; ++n) {
        const double x = 40.0 * std::sin(2.0 * kPi * 1000.0 * n / kRate);
        const double v = stage.solve(rest_a + x, rest_b - x);
        stage.commit();
        if (n >= kFrom) sum += v * v;
    }
    o.rms = std::sqrt(sum / (kSamples - kFrom));
    check(stage.restarts() == 0, "power stage restarts", static_cast<double>(stage.restarts()));
    return o;
}

void half_power_is_less(const Preamp& amp) {
    const Output full = play(false, amp.rest_a, amp.rest_b);
    const Output half = play(true, amp.rest_a, amp.rest_b);
    check(full.idle_amps > 0.015 && full.idle_amps < 0.06, "idle current per valve, A", full.idle_amps);
    check(std::isfinite(full.rms) && full.rms > 2.0, "full power on the load, V rms", full.rms);
    check(half.rail < 0.85 * full.rail, "half power rail, V", half.rail);
    check(half.rms < 0.9 * full.rms, "half power on the load, V rms", half.rms);
}

}  // namespace

int main() {
    parts_are_all_assumed();
    load_copies_match();
    Preamp amp;
    if (amp.prepare()) {
        stages_rest_and_amplify(amp);
        controls_work(amp);
        half_power_is_less(amp);
        stages_hold_when_driven(amp);
    }
    return failures == 0 ? 0 : 1;
}
