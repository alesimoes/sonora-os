// SPDX-License-Identifier: GPL-3.0-or-later
//
// The side chain's two tube stages, as the class uses them (private to
// common/dsp: the public face is as2a_sidechain.h). The drawn values are
// the drawing's (research note, section 3); the pentode's set is a
// stand-in (see as2a_sidechain.h).
#pragma once

#include <vector>

#include "sonora/dsp/as2a_sidechain.h"
#include "sonora/rt.h"

namespace sonora::dsp::as2a_sc {

// ---- the drawn parts, ohms, farads, volts ----
constexpr double kPotOhms = 100e3;
constexpr double kWiperCapF = 470e-12;
constexpr double kStopperOhms = 4.7e3;     // pot to triode grids, and pentode grid
constexpr double kGridJoinOhms = 2e3;      // joins the two triode grids
constexpr double kTriodeSupplyV = 180.0;
constexpr double kTriodePlateOhms = 220e3; // the AC load
constexpr double kTriodeDecoupleOhms = 10e3;  // bypassed by 47u: DC only
constexpr double kTriodeCathodeOhms = 1e3;
constexpr double kCoupleF = 22e-9;
constexpr double kCoupleHpF = 1e-9;        // the HP 150 Hz switch
constexpr double kGridLeakOhms = 1e6;
// The pair's output resistance seen by the coupling: 220k in parallel with
// the pair's own (a 12AX7 section's rp 62.5k + 101 x 2k shared cathode,
// halved for two sections): about 82.5k. An estimate from the device, not a
// drawn part.
constexpr double kAmpRoutOhms = 82.5e3;
constexpr double kPentodeSupplyV = 220.0;
// Read from the owner's schematic (2026-12-02): 220 V -- 10k -- plate, and
// separately 220 V -- 220k -- screen (the 220k line crosses the plate wire
// with no junction). The screen node has 22k in series with 47u to ground
// (a bypass: no DC path), so at DC the screen is 220 V - 220k x Ig2.
constexpr double kPentodePlateOhms = 10e3;
constexpr double kScreenFeedOhms = 220e3;
constexpr double kScreenSeriesOhms = 22e3;
constexpr double kScreenF = 47e-6;
constexpr double kPentodeCathodeOhms = 330.0;
constexpr double kPentodeCathodeF = 330e-6;
// Grid conduction: the pentode's grid cannot rise past this (a diode drop
// less the contact potential): the 1M leak and the coupling charge instead.
constexpr double kPentodeGridClampV = 0.3;
// The panel's DC block: .022 into an assumed 1M leakage (not published).
constexpr double kPanelBlockOhms = 1e6;
constexpr double kPanelBlockF = 22e-9;
// The grid-input table's span, volts at the triode grid.
constexpr double kTableSpanV = 32.0;
constexpr int kTableSize = 4096;

// Koren's pentode form (see as2a_sidechain.h): the owner's tube, a
// 6P1P-EV = EL90 = 6AQ5, fitted to the published nominal point Va = Vg2 =
// 250 V, Vg1 = -12.5 V: Ip 45 mA, Ig2 4.5 mA, gm 4.5 mS, rp 52 k. mu
// (screen) 9.5 puts cutoff at -26 V; kp 100 a soft knee; ex 1.35 as Koren's
// power pentodes. kvb 39 sets rp (slope / Ip = 1 / (52k x 45 mA) solved for
// kvb); kg1 and kg2 then give the two currents. Calculated here: Ip 45.04
// mA, Ig2 4.50 mA, gm 4.38 mS, rp 51.6 k.
struct PentodeSet {
    double mu, ex, kg1, kg2, kp, kvb;
};
constexpr PentodeSet k6aq5{9.5, 1.35, 2180.0, 7700.0, 100.0, 39.0};
constexpr PentodeSet kPentode = k6aq5;

// Plate current is core * atan(vpk / kvb); the screen current needs no plate.
double pentode_core(double vgk, double vg2, const PentodeSet& p = kPentode) noexcept SONORA_RT;
double pentode_screen_current(double vgk, double vg2, const PentodeSet& p = kPentode) noexcept SONORA_RT;
// Plate voltage on the 10k load for the given core, from a guess: bounded
// Newton, six steps, clamped to [0, supply].
// The screen node: 220k from the supply, the tube's Ig2, and the bypass
// capacitor's voltage vc behind 22k; two Newton steps from the last node
// voltage, clamped to [5, 300].
double pentode_screen_node(double vgk, double vc, double v_guess) noexcept SONORA_RT;
double pentode_plate(double core, double vp_guess) noexcept SONORA_RT;

struct PentodeOp {
    double cathode_v = 0.0, screen_v = 0.0, plate_v = 0.0;
};
// The quiescent point (grid at 0 V), solved by bisection: prepare() only.
PentodeOp pentode_operating_point();

// The triode pair's AC plate voltage against grid-input volts, uniform over
// [-kTableSpanV, +kTableSpanV], zero at zero input: prepare() only.
std::vector<double> build_triode_table(As2aPairWiring wiring);

}  // namespace sonora::dsp::as2a_sc
