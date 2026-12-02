// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS-2A audio path's component values, tube parameter sets and
// calibration constants, in one place (ADR-0356, research
// brain/research/as-2a-owner-circuit.md section 3). Values are the owner's
// drawing (rev 2.2) unless marked STAND-IN: the drawing does not name the
// output tube or the core's iron, so those are ours, and this is the one
// block to change when a measurement says otherwise.
#pragma once

#include "sonora/dsp/triode.h"
#include "sonora/dsp/transformer.h"

namespace sonora::dsp::as2a {

// ---- calibration ---------------------------------------------------------
// 0 dBFS = +12 dBu (rms, 0.7746 V at 0 dBu) as a sine peak, volts.
inline constexpr double kRefPeakVolts = 4.361045552334137;
// A calibration tone at this fraction of full scale, small enough that the
// circuit is linear at it (THD well under 0.05 %), sets the input trim.
inline constexpr double kCalibrationLevel = 1.0e-4;

// ---- supplies ------------------------------------------------------------
inline constexpr double kRail180 = 180.0;  // V1, V2 plates (zener-held, stiff)
inline constexpr double kRail220 = 220.0;  // the output transformer's centre tap
inline constexpr double kCentreTapOhms = 100.0;   // asa.py's Rct; the choke, research 5.9
inline constexpr double kSagOhms = 100.0;         // the choke as a series resistance
inline constexpr double kSagFarads = 680e-6;      // the reservoir, drawn

// ---- input: T1, the pads, the Limit switch, the cell's shunt --------------
inline constexpr double kT1Ratio = 0.5;           // 4000:2000 turns
// STAND-IN: the drawing gives turns only. 600 ohm source into a 50 H
// primary puts the magnetising corner near 2 Hz; the leakage corner is
// above the audio band.
inline constexpr double kT1HighPassHz = 2.0;
inline constexpr double kT1LowPassHz = 60000.0;
inline constexpr double kPadSeriesOhms = 68e3;    // the 68k shunt sits across T1's secondary: no effect
inline constexpr double kLimitOhms = 10e3;        // shorted by the Limit switch when closed
inline constexpr double kGridLeakOhms = 100e3;    // the cell's shunt is in parallel with this
inline constexpr double kCellMinOhms = 50.0;      // keeps the divider finite
inline constexpr double kCellDarkOhms = 1.0e9;      // as2a_link.h: the largest value the side chain gives
inline constexpr double kLimitSmoothSeconds = 0.002;

// ---- V1, V2: 12AX7 -------------------------------------------------------
inline constexpr double kV1PlateOhms = 220e3;
inline constexpr double kV1CathodeOhms = 1e3;
inline constexpr double kV1CathodeFarads = 330e-6;
inline constexpr double kCoupling1Farads = 0.033e-6;
inline constexpr double kLeakOhms = 1e6;
// Miller capacitance at V1's grid: Cgk 2.3 pF, Cgp 2.4 pF times (1 + the
// stage gain, about 60 at the signal's frequency).
inline constexpr double kV1MillerFarads = (2.3 + 2.4 * 61.0) * 1e-12;
inline constexpr double kV2PlateOhms = 22e3;
inline constexpr double kV2CathodeOhms = 22e3;
inline constexpr double kCoupling2Farads = 0.047e-6;

// ---- V3A, V3B: push-pull triodes into T2 -----------------------------------
inline constexpr double kV3CathodeOhms = 330.0;
inline constexpr double kV3CathodeFarads = 330e-6;
inline constexpr double kT2PrimaryTurns = 3200.0;
inline constexpr double kT2SecondaryTurns = 600.0;
inline constexpr double kLoadOhms = 600.0;
inline constexpr double kT2TurnsRatio = kT2PrimaryTurns / kT2SecondaryTurns;
// Plate to plate, 17.07k. Each plate then sees a quarter of it per unit of
// differential current (the push-pull derivation in as2a_output.cpp).
inline constexpr double kReflectedLoadOhms = kLoadOhms * kT2TurnsRatio * kT2TurnsRatio;
// Secondary volts per volt of one plate's swing (both plates, then the turns).
inline constexpr double kT2SecondaryPerPlateVolt = 2.0 / kT2TurnsRatio;

// ---- the tube parameter sets (Koren, Glass Audio 8(5), 1996) --------------
inline TriodeDevice device_12ax7() { return TriodeDevice{}; }  // TriodeDevice's defaults are the 12AX7
// STAND-IN: a 12AU7-class set, the owner's study's (asa.py). Not named in
// the drawing; the study's 15 mA and 3 W per side exceed a real 12AU7's
// rating, so a larger low-mu triode is likely (research 5.8).
inline TriodeDevice device_output_standin() {
    TriodeDevice d;
    d.k_mu = 21.5;
    d.k_ex = 1.3;
    d.k_kg1 = 1180.0;
    d.k_kp = 84.0;
    d.k_kvb = 300.0;
    d.k_rgi = 2000.0;
    return d;
}

// ---- T2's iron (STAND-IN) ------------------------------------------------
// OutputStage's Jiles-Atherton core. The signal unit of the stage is
// kT2VoltsPerUnit volts of one plate's swing.
//
// Low-field inductance. At the levels a -40 dBFS tone makes (microamperes of
// magnetising current, far under the coercivity k) the irreversible part of
// the core does not move, and the slope is the reversible one:
//     L_low = l_core (1 + c m_sat / (3 a)) / (1 - alpha c m_sat / a)
// With the tube-amp defaults (a 0.02 A, l_core 0.05 H) that is 20 H, not
// the 67 H of the anhysteretic slope the first stand-in was sized on, and
// against the push-pull pair's 2.5 kohm (rp 6.1k in parallel with R_pp/4)
// the corner was 19.9 Hz: -3.4 dB at 20 Hz. The owner's circuit
// (dist/simulacao/asa.py, its default 2:1 T2 with 10 H halves, ac against
// 1 kHz: -1.04 dB at 20 Hz, -0.46 dB at 30 Hz; with the couplings' 0.5 dB
// taken out, T2 is a single pole near 7.3 Hz) wants about 7 Hz, so L_low
// about 57 H. The same netlist at the real 3200:600 reads -5.0 dB at 20 Hz:
// 40 H of primary is a study's figure, the ADR's 20 Hz bar asks for more
// iron, and the iron is a stand-in (the drawing gives turns only).
//
// The current axis of the loop is scaled by kT2CurrentScale (a, k and alpha,
// all currents); l_core and m_sat are kept, so the saturation flux
// l_core m_sat (4 V s) and the shape of the curve against flux are
// the iron they were: the same material wound with more turns, which draws
// less magnetising current for the same flux. L_low is then 57.7 H, the
// corner 6.9 Hz.
inline constexpr double kT2VoltsPerUnit = 100.0;
inline constexpr double kT2CurrentScale = 0.35;
inline CoreParams t2_core() {
    CoreParams p;
    p.l_core = 0.05;
    p.a *= kT2CurrentScale;
    p.k *= kT2CurrentScale;
    p.alpha *= kT2CurrentScale;
    return p;
}

}  // namespace sonora::dsp::as2a
