// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the heads' cascade voicings (cascade.h) are written with: tone stacks,
// power stages, and the knobs of a channel's bank. Not real-time.
#pragma once

#include <algorithm>

#include "cascade.h"
#include "heads.h"
#include "sonora/dsp/power_tubes.h"

namespace sonora::native::amp::voicing {

// Treble, bass and middle pots, slope resistor, then their three capacitors.
inline constexpr dsp::ToneStackCircuit kCleanStack = {250e3, 250e3, 10e3, 100e3, 250e-12, 100e-9, 47e-9};
inline constexpr dsp::ToneStackCircuit kDriveStack = {250e3, 1e6, 25e3, 47e3, 500e-12, 22e-9, 22e-9};
inline constexpr dsp::ToneStackCircuit kBritishStack = {220e3, 1e6, 22e3, 33e3, 470e-12, 22e-9, 22e-9};
// Treble and bass only: the middle is a fixed resistor.
inline constexpr dsp::ToneStackCircuit kChimeStack = {1e6, 1e6, 10e3, 100e3, 56e-12, 22e-9, 22e-9};

inline PowerSpec beam_tetrodes() { return {dsp::tube_6l6gc().device, 460.0, -50.0, 4200.0, 0.0}; }
inline PowerSpec big_pentodes() { return {dsp::tube_el34().device, 450.0, -38.0, 3500.0, 0.0}; }
inline PowerSpec small_pentodes() { return {dsp::tube_el84().device, 320.0, -11.0, 8000.0, 0.0}; }

// The phase inverter's resistance as a source for the power grids' current:
// between Ra / 2 and Ra || ra (estimated; research note section 5).
constexpr double kInverterSourceOhms = 45e3;
// Where a full-power sine reaches the core's knee (estimated; note 6.4).
constexpr double kLargeCoreHz = 40.0, kSmallCoreHz = 70.0;
// A valve's mean screen current at full drive over rest (estimated; the sheets
// give 8 mA for a 6L6GC pair and 13 mA for a KT88 one, note section 2). The
// load line's own figure is several times that, so only its shape is used.
constexpr double kScreenRiseA = 0.012;
// A small cathode-biased pair's current rise at full drive: 2 x 36 to 2 x 46 mA
// (note section 2, the 130 ohm class AB row). The load line's is several times
// that.
constexpr double kCathodeRiseA = 0.020;

// The long-tailed pair of the big heads' prints: 82k and 100k over 470 ohm and
// 14.7k. The supply is the head's.
inline InverterSpec inverter_pair(double supply_v) { return {supply_v}; }
// 100k and 100k over 1.2k and 47k.
inline InverterSpec long_tail_47k(double supply_v) { return {supply_v, 100e3, 100e3, 1.2e3, 47e3}; }

// The power end: the pair's parts from the printed power stage, the inverter
// and the transformer's inductance (note 6.3, the nearest maker part; an
// estimate for the head) as given.
inline void power_end(CascadeChannel& c, const dsp::PowerStageSpec& w, const InverterSpec& pi, double primary_h,
                      double saturation_hz) {
    c.parts = {true,
               pi,
               kInverterSourceOhms + w.grid_stop_ohms.v,
               w.coupling_f.v,
               w.grid_leak_ohms.v,
               static_cast<double>(w.tubes_per_side),
               w.rail.source_ohms.v,
               w.rail.reservoir_f.v,
               w.screen_ohms.v,
               w.cathode_ohms.v,
               w.cathode_f.v,
               kScreenRiseA,
               kCathodeRiseA,
               primary_h,
               saturation_hz};
}

// Gain, Master and the tone stack of one bank; Presence and Depth are the head's.
inline void tone_bank(CascadeKnobs& k, std::uint32_t bank) {
    k.bass = static_cast<std::uint8_t>(channel_knob(HeadKnob::Bass, bank));
    k.middle = static_cast<std::uint8_t>(channel_knob(HeadKnob::Middle, bank));
    k.treble = static_cast<std::uint8_t>(channel_knob(HeadKnob::Treble, bank));
}
inline std::uint8_t knob(HeadKnob k) { return static_cast<std::uint8_t>(k); }

inline void add(CascadeChannel& c, const StageSpec& s) { c.stage[c.stages++] = s; }

// Starting points a head may copy into its own file and change.
struct Drive {
    double in_rk, in_hz, mid_hz, cold_hz;  // the coupling high-passes keep hum and boom out
    double plate_hz;
    double gain, body_hz, body_db, snub_hz;
};

// Input, second, [a gain stage more], cold clipper, third, then the stack.
inline CascadeChannel high_gain(const Drive& d, bool extra, const dsp::ToneStackCircuit& stack) {
    CascadeChannel c;
    add(c, cascade_stage(d.in_rk, d.in_hz, 10e3, 0.09, 68e3));
    add(c, cascade_stage(1.8e3, d.mid_hz, d.plate_hz, 0.035));
    if (extra) add(c, cascade_stage(1.8e3, d.mid_hz, d.plate_hz, 0.035));
    add(c, cascade_stage(8.2e3, d.cold_hz, d.plate_hz, 0.22, 470e3, false));
    add(c, cascade_stage(1.5e3, 30.0, d.plate_hz, 0.8));
    c.stack = stack;
    c.stack_after = c.stages - 1;
    c.gain_at_noon = d.gain;
    c.body_hz = d.body_hz;
    c.body_db = d.body_db;
    c.snub_hz = d.snub_hz;
    return c;
}

// A lower-gain channel: clean at the bottom of its Gain, crunch at the top.
inline CascadeChannel crunch(double coupling_hz, const dsp::ToneStackCircuit& stack) {
    CascadeChannel c;
    add(c, cascade_stage(1.5e3, 40.0, 12e3, 0.25, 68e3));
    add(c, cascade_stage(1.8e3, coupling_hz, 10e3, 0.1));
    add(c, cascade_stage(1.5e3, 30.0, 10e3, 0.6));
    c.stack = stack;
    c.stack_after = 2;
    c.gain_at_noon = 0.14;
    c.body_db = 5.0;
    c.snub_hz = 5500.0;
    return c;
}

inline CascadeChannel clean(const dsp::ToneStackCircuit& stack) {
    CascadeChannel c;
    add(c, cascade_stage(1.5e3, 30.0, 14e3, 1.0, 34e3));
    add(c, cascade_stage(1.5e3, 30.0, 12e3, 0.5));
    c.stack = stack;
    c.gain_at_noon = 0.16;
    c.body_db = 4.0;
    c.snub_hz = 9000.0;
    return c;
}

// The played head: the voicing, on the load its printed circuit drives.
inline HeadSpec played(const CascadeChannel& c, const HeadSpec& printed) {
    HeadSpec h;
    h.cascade = {true, c};
    h.power.load.nominal_ohms = printed.power.load.nominal_ohms;
    return h;
}

}  // namespace sonora::native::amp::voicing
