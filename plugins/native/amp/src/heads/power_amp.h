// SPDX-License-Identifier: GPL-3.0-or-later
//
// The power end of a cascade head (cascade.h, ADR-0417 amendment 6), per
// channel and per top-rate sample:
//
//   invert(): the long-tailed pair's static curve (ADAA)
//   output(): grids, each charging its coupling capacitor on grid current
//             --> the pair on its load line, its bias moved by that charge and
//                 by a shared cathode resistor (ADAA, between bias slices)
//             --> the transformer's inductance and core
//             --> the speaker on the amplifier, the loop opening at the clip
//
// The rail and the screens drop on the current the load line says the valves
// draw, and take the drive's ceiling down with them.
//
// Nothing here is solved per sample: the states are one-poles, and they only
// move a curve's input, bias or scale.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "../valve_curves.h"
#include "cascade.h"
#include "sonora/dsp/adaa.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/power_stage.h"
#include "sonora/rt.h"

namespace sonora::native::amp {

inline dsp::SvfCoeffs matched(dsp::Shape shape, double hz, double q, double db, double rate) noexcept SONORA_RT {
    return dsp::to_svf(dsp::design_matched({shape, hz, q, db}, rate));
}

class PowerAmp {
public:
    static constexpr std::uint32_t kSlices = 5;

    // Not real-time: the tables. `load` is the rig's speaker.
    bool prepare(const CascadeChannel& v, const dsp::SpeakerLoad& load, double top_rate);
    void reset() noexcept SONORA_RT;
    // The SAG knob: 30 is the circuit's own supply, 0 a stiff one.
    void set_sag(double percent) noexcept SONORA_RT { sag_ = percent / 30.0; }
    // Volts at the power grids, in and out.
    double invert(double x) noexcept SONORA_RT { return has_inverter_ ? inverter_.process(x) : x; }
    // The power grids' drive in, the speaker's signal out.
    double output(double x) noexcept SONORA_RT;
    // 0 while the loop holds, to 1 well into the clip.
    double loop_open() const noexcept SONORA_RT { return open_; }
    void copy_state(const PowerAmp& from) noexcept SONORA_RT;

private:
    struct OnePole {
        double a = 0.0, z = 0.0;
        double low(double x) noexcept SONORA_RT { return z = x + a * (z - x); }
    };
    // Every state, apart from the curves' own: what copy_state copies.
    struct State {
        double charge_a = 0.0, charge_b = 0.0, cathode_v = 0.0, rail_v = 0.0, screen_v = 0.0;
        double y1 = 0.0, F1[2] = {}, open = 0.0;
        std::uint32_t slice = 0;
        OnePole iron_low, iron_high;
        dsp::SvfState resonance, coil, resonance_open, coil_open;
    };

    bool build_tables(const CascadeChannel& v);
    void design_speaker(const CascadeChannel& v, const dsp::SpeakerLoad& load, double top_rate);
    void design_parts(const CascadePower& q, double top_rate) noexcept;
    double pair(double y, double shift) noexcept SONORA_RT;
    void supply(double drive) noexcept SONORA_RT;

    State s_;
    double open_ = 0.0, sag_ = 1.0;
    bool has_inverter_ = false, looped_ = false;
    std::uint32_t slices_ = 1;
    dsp::ValveCurve inverter_;
    std::array<dsp::ValveCurve, kSlices> pair_;
    PowerCurrents currents_;
    double bias_v_ = 0.0, supply_v_ = 1.0, shift_max_ = 0.0, inv_shift_ = 0.0;
    double charge_step_ = 0.0, charge_leak_ = 0.0;
    double screen_scale_ = 0.0, cathode_scale_ = 0.0;  // the load line's currents to the sheets'
    double cathode_step_ = 0.0, cathode_ohms_ = 0.0;
    double rail_step_ = 0.0, rail_ohms_ = 0.0, screen_step_ = 0.0, screen_ohms_ = 0.0, pairs_ = 1.0;
    double core_gain_ = 0.0, core_drop_ = 0.0, clip_v_ = 1e9, open_step_ = 0.0;
    dsp::SvfState::Derived resonance_, coil_, resonance_open_, coil_open_;
};

}  // namespace sonora::native::amp
