// SPDX-License-Identifier: GPL-3.0-or-later
//
// What PowerStage::prepare() refuses, and why. Internal to common/dsp.
#pragma once

#include <cmath>

#include "sonora/dsp/power_stage.h"

namespace sonora::dsp::power_stage {

inline bool positive(double v) noexcept { return v > 0.0 && std::isfinite(v); }
inline bool not_negative(double v) noexcept { return v >= 0.0 && std::isfinite(v); }

inline const char* check(const PowerStageSpec& s, double rate) noexcept {
    const PentodeDevice& d = s.device;
    const OutputTransformerSpec& t = s.transformer;
    const SpeakerLoad& l = s.load;
    const RailSpec& r = s.rail;
    if (!positive(rate)) return "power stage: sample rate";
    if (!positive(d.mu) || !positive(d.ex) || !positive(d.kg1) || !positive(d.kg2) || !positive(d.kp) ||
        !positive(d.kvb))
        return "power stage: valve parameters";
    if (s.tubes_per_side < 1) return "power stage: no valves";
    if (!positive(s.coupling_f.v) || !positive(s.grid_leak_ohms.v) || !not_negative(s.grid_stop_ohms.v) ||
        !not_negative(s.screen_ohms.v) || !positive(s.grid_current_ohms.v) || !std::isfinite(s.bias_v.v))
        return "power stage: grid or screen part";
    if (!not_negative(s.cathode_ohms.v) || (s.cathode_ohms.v > 0.0 && !positive(s.cathode_f.v)))
        return "power stage: a cathode resistor needs its capacitor";
    if (!positive(t.plate_to_plate_ohms.v) || !positive(t.primary_h.v) || !not_negative(t.leakage_h.v) ||
        !not_negative(t.winding_ohms.v) || !not_negative(t.winding_f.v))
        return "power stage: transformer";
    const CoreParams& c = t.core;
    if (!positive(c.m_sat) || !positive(c.a) || !positive(c.k) || !(c.c >= 0.0 && c.c < 1.0) ||
        !not_negative(c.alpha) || !(c.alpha * c.c * c.m_sat < 3.0 * c.a))
        return "power stage: core";
    if (!positive(l.nominal_ohms.v) || !positive(l.r_coil.v) || !not_negative(l.l_coil.v) ||
        !positive(l.resonance_hz.v) || !positive(l.q_mechanical.v) || !positive(l.q_electrical.v))
        return "power stage: speaker load";
    // Either part alone would be a short across the other: a mistake, not a load.
    if (!(positive(l.l_eddy.v) && positive(l.r_eddy.v)) && !(l.l_eddy.v == 0.0 && l.r_eddy.v == 0.0))
        return "power stage: speaker eddy branch";
    if (!positive(r.idle_v.v) || !positive(r.screen_idle_v.v) || !not_negative(r.source_ohms.v) ||
        !positive(r.reservoir_f.v))
        return "power stage: supply";
    return nullptr;
}

}  // namespace sonora::dsp::power_stage
