// SPDX-License-Identifier: GPL-3.0-or-later
//
// What PowerStage carries from sample to sample and through one solve
// (power_stage.cpp). Internal to common/dsp.
#pragma once

#include "power_stage_solve.h"

namespace sonora::dsp::power_stage {

struct State {
    // Companion history sources: coupling capacitors, tank.
    double h_coupling[2] = {};
    double h_cap = 0.0, h_ind = 0.0;
    // The load's branch: its current, and what of it goes through the eddy
    // inductance; that one's voltage, the leakage's and the coil's.
    double i_load = 0.0, i_eddy = 0.0, v_eddy = 0.0, v_leak = 0.0, v_coil = 0.0;
    double i_wind = 0.0;  // through the winding's capacitance
    double i_mag = 0.0, m = 0.0, m_irr = 0.0, psi = 0.0, e = 0.0;
    double e_before = 0.0, dpsi = 0.0;  // for the first guess
    bool kicked = false;
    double vk = 0.0, v_res = 0.0, i_plates = 0.0;
};

// The inductors' companions for one share of the new sample, theta: the new
// voltage is z (i - i_last) - old v_last.
struct Rule {
    double old = 1.0;          // (1 - theta) / theta
    double flux_rate = 0.0;    // 1 / (theta T)
    double z_leak = 0.0, z_coil = 0.0;
    double g_eddy = 0.0, r_eddy = 0.0;  // theta T / L, and with its resistance across it; 0: none
    double z_load = 1.0, y_load = 1.0;  // of the whole branch, and 1 / z_load
    double g_wind = 0.0;                // the winding's capacitance: i = g (e - e_last) - old i_last
    double y_node = 1.0;                // y_load and g_wind, what hangs across the core
    double min_slope = 1.0;             // F's least
    double share = 1.0;  // of the magnetising node's voltage at the load, over the turns
};

// One half's grid and valve, worked out at an inverter's plate voltage.
struct Grid {
    double plate = 0.0;
    double vx = 0.0, dvx = 0.0;    // the node before the stoppers, and by the plate
    double ig = 0.0, dig = 0.0;    // per valve, by the plate
    double dvg = 0.0;              // the grid by the plate
    ValveAt valve;
};

// What the last solve() found: the state to commit and what the slopes need.
struct Trial {
    double vx[2] = {}, ig[2] = {};
    double drive_slope[2] = {};  // d(side's plate current) / d(its inverter plate)
    double i_mag = 0.0, m = 0.0, m_irr = 0.0, psi = 0.0, e = 0.0, dpsi = 0.0;
    double i_wind = 0.0, i_load = 0.0, i_eddy = 0.0, v_tank = 0.0, v_leak = 0.0, v_coil = 0.0, v_eddy = 0.0;
    double i_plates = 0.0, i_screens = 0.0;
    double de = 0.0, df = 1.0;  // d(e) / di and dF / di, the loop open
    bool valid = false;         // the last solve() was finite
};

}  // namespace sonora::dsp::power_stage
