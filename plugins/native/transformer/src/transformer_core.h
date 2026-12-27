// SPDX-License-Identifier: GPL-3.0-or-later
//
// The transformer's circuit and core constants, shared by process() and by
// the analytic response the editor draws (ADR-0272), so the graph cannot
// drift from the sound.
#pragma once

#include "sonora/dsp/math.h"
#include "sonora/dsp/transformer.h"
#include "sonora/native/transformer.h"

namespace sonora::native::transformer_core {

using namespace transformer;

// The Jiles-Atherton constants of a core. All the currents scale together
// (Ms, a, k) with the inductance the other way, which leaves the shape of
// the loop alone and moves the two things the specification names: the
// saturation flux Lc Ms, and the low-field inductance. The shape ratios are
// those of common/dsp's output stage default (Ms / a = 4000, k / Ms = 7.5e-5,
// c = 0.3, alpha = 2e-5), whose behaviour test_transformer holds.
//
// Soft: a gapped core. The gap's reluctance in series is linear, so it divides
// the ratio of the slopes at the origin and past the knee: Ms / a falls from
// 4000 to 20 with the low-field inductance and the saturation flux held. The
// coercive field follows the lower permeability: k / Ms = 0.02. The two figures
// are ours, chosen for a distortion that climbs over some 20 dB of drive
// (transformer.h has the numbers), not a particular part's.
inline dsp::CoreParams core_params(const CoreSpec& spec, double r_parallel, bool soft) {
    dsp::CoreParams p;
    const double shape = soft ? 20.0 : 4000.0;
    const double chi = shape / 3.0;  // Ms / 3a, the anhysteretic slope at the origin
    // The reversible part moves on a demagnetised core below the coercive
    // field: the low-field slope is c times the anhysteretic one, with the
    // domain coupling's feedback.
    const double chi_low = p.c * chi / (1.0 - p.alpha * chi);
    const double l_low = r_parallel / (dsp::kTwoPi * spec.corner_hz);
    p.l_core = l_low / (1.0 + chi_low);
    p.m_sat = spec.flux_vs / p.l_core;
    p.a = p.m_sat / shape;
    p.k = (soft ? 0.02 : 7.5e-5) * p.m_sat;
    return p;
}

// The circuit of the processor: a stiff driver through Rs into the core in
// parallel with RL, one channel.
inline dsp::TransformerCircuit circuit() noexcept {
    dsp::TransformerCircuit ckt;
    ckt.volts_per_unit = kVoltsPerUnit;
    ckt.r_source = kRSource;
    ckt.r_load = kRLoad;
    // A stiff supply a long way above anything the input reaches: the
    // driver is a source, and the core is the only nonlinearity.
    ckt.v_rail_idle = 1e6;
    ckt.r_supply = 0.0;
    return ckt;
}

inline double r_parallel() noexcept { return kRSource * kRLoad / (kRSource + kRLoad); }

}  // namespace sonora::native::transformer_core
