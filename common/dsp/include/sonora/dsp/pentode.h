// SPDX-License-Identifier: GPL-3.0-or-later
//
// A pentode (or beam-power tetrode) and the transformer-loaded output
// stage around it, solved per sample (ADR-0011 §2.1, "triode and pentode
// models"; ADR-0357). The device law is the published one:
//
// - N. Koren, "Improved vacuum tube models for SPICE simulations", Glass
//   Audio 8(5), 1996, the pentode form of equation (4):
//     E1  = (Vg2k / kp) log(1 + exp(kp (1 / mu + Vg1k / Vg2k)))
//     Ip  = (E1^ex / kg1) (1 + sgn(E1)) atan(Vpk / kvb)
//     Ig2 = (max(Vg1k + Vg2k / mu, 0))^1.5 / kg2   (fixed 3/2 power)
//   The screen voltage takes the place of the triode's sqrt(kvb + Vpk^2),
//   which is what makes the plate current nearly independent of the plate
//   voltage above the knee; atan(Vpk / kvb) is the knee itself.
//
// The default PentodeDevice values are nominal, in the range of the
// published Koren-form fits for small power pentodes, and are NOT a fit to
// any one valve. The slice that voices a processor with a pentode (plan
// plugins.valve_drive, PR-7) replaces them with values fitted to published
// datasheet curves, with their provenance recorded in brain/research.
//
// The stage (textbook single-ended output stage; values ours):
//
//   B+ --[primary, reflected load r_load]-- p     screen at screen_v
//   vin + grid_bias_v -- g                        cathode at 0 V
//
// The primary's winding resistance is neglected, so the plate rests at B+
// and moves along the AC load line vp = B+ - r_load (Ip - Ip_rest). That
// line is the static part of the stage; the transformer's own reactance
// (primary inductance, leakage) is transformer.h's and is composed by the
// processor that owns the iron. With no state the stage is memoryless:
// one scalar equation per sample, monotone in vp because Ip grows with
// Vpk, solved by Newton's method kept inside a bracket (bisection when a
// Newton step leaves it), so it always converges in kMaxIterations.
//
// Run it oversampled (oversampling.h) or through ValveCurve's
// anti-derivative path (adaa.h): the device generates harmonics without
// limit and this solver has no anti-aliasing of its own.
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::dsp {

struct PentodeDevice {
    double mu = 20.0;     // screen amplification factor
    double ex = 1.35;     // exponent
    double kg1 = 700.0;   // plate-current scale
    double kg2 = 4500.0;  // screen-current scale
    double kp = 150.0;    // log-exp transition sharpness
    double kvb = 30.0;    // knee voltage, volts
};

struct PentodeCurrents {
    double ip = 0.0, ig2 = 0.0;
    double dip_dvpk = 0.0;  // for the stage's Newton step
};

// Koren's pentode law, exactly as written above. Volts in, amperes out.
// Defined for every finite input; the plate current is 0 at and below
// cutoff (E1 <= 0) and for Vpk <= 0 (no reverse conduction). A screen at
// or below 0 V conducts nothing.
PentodeCurrents pentode_currents(const PentodeDevice& d, double vg1k, double vg2k,
                                 double vpk) noexcept SONORA_RT;

struct PentodeStageCircuit {
    double supply_v = 250.0;      // B+ at the primary's centre
    double screen_v = 250.0;      // screen grid, held by its own supply
    double grid_bias_v = -7.0;    // control grid at rest (fixed bias)
    double r_load = 5000.0;       // load reflected into the primary
};

class PentodeStage {
public:
    static constexpr std::uint32_t kMaxIterations = 40;
    // The load-line residual the solver stops at, in volts: a microvolt on
    // a plate that swings hundreds of volts is far below the output's float
    // resolution. Measured worst case over the whole input range (vin
    // +-200 V, 0.7 mV steps): 9 iterations (10 at 1e-9 V; 39 before the
    // bracket was closed). test_valve_stage holds the count.
    static constexpr double kToleranceV = 1e-6;
    // Inputs are bounded here, as TriodeStage bounds its own: past it the
    // grid is long past cutoff or saturation and only the solver's range
    // would change.
    static constexpr double kMaxInputV = 200.0;

    // Not real-time. Solves the rest point. False when the device draws
    // no current at rest (the circuit is cut off and has no gain).
    bool prepare(const PentodeStageCircuit& circuit = {}, const PentodeDevice& device = {});
    void reset() noexcept SONORA_RT {}

    // Grid signal in volts (around the bias), the plate's swing out:
    // vp - B+. Inverting, like any common-cathode stage.
    double tick(double vin) const noexcept SONORA_RT;
    // The plate voltage for a grid signal: the load line solved.
    double plate_voltage(double vin) const noexcept SONORA_RT;

    double rest_plate_current() const noexcept { return ip_rest_; }
    const PentodeStageCircuit& circuit() const noexcept { return c_; }
    const PentodeDevice& device() const noexcept { return d_; }
    // The most iterations one sample has taken since prepare() or the last
    // reset_iteration_stats(): the real-time cost bound, for tests.
    std::uint32_t max_iterations() const noexcept { return max_iterations_; }
    void reset_iteration_stats() noexcept { max_iterations_ = 0; }

private:
    double residual(double vg1k, double vp, double& slope) const noexcept SONORA_RT;

    PentodeStageCircuit c_;
    PentodeDevice d_;
    double ip_rest_ = 0.0;
    double vp_max_ = 0.0;
    // Statistics only; written by the solve on the audio thread.
    mutable std::uint32_t max_iterations_ = 0;
};

}  // namespace sonora::dsp
