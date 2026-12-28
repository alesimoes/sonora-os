// SPDX-License-Identifier: GPL-3.0-or-later
//
// The power valves' Koren parameters (power_tubes.h, pentode.h). All four are
// fitted by us: least squares on the logarithm of plate current,
// transconductance and, at a tenth of the weight, screen current, over a few
// points of published data, kept near the published figures where the points
// do not decide. kvb, the knee, is not decided by any of them (all are far
// above it) and is kept at Koren's figure or assumed.
//
// Koren's own 6L6CG and KT88 (N. Koren, Glass Audio 8(5), 1996, Table 1;
// normankoren.com/Audio/Tubemodspice_article.html) were checked first and not
// taken: against the same points their screen current is 1.6 to 3.9 times the
// sheets' and their plate current up to 19 % high, and the screen resistors'
// drop depends on the first.
//
// Errors below are model against sheet, at each point in the order given.
// Points are (plate V, screen V, grid V: plate mA, screen mA, mA/V).
#include "sonora/dsp/power_tubes.h"

namespace sonora::dsp {

namespace {

constexpr PowerTube tube(double mu, double ex, double kg1, double kg2, double kp, double kvb,
                         Origin origin) noexcept {
    return {{mu, ex, kg1, kg2, kp, kvb}, origin};
}

}  // namespace

// 6L6GC, class A1 (JJ Electronic and GE/TAD sheets, figures as quoted):
// (250, 250, -14: 72, 5, 6.0), (350, 250, -18: 54, 2.5, 5.2).
// Plate +3.4, -2.3 %; screen -1.5, +1.5 %; gm +0.4, -2.4 %.
PowerTube tube_6l6gc() noexcept { return tube(9.927, 1.2, 839.8, 7591.0, 36.5, 12.0, Origin::Sourced); }

// EL34, Ei-RC Nis data sheet (frank.pocnet.net/sheets/084/e/EL34.pdf), class A
// and the idle of two class B conditions:
// (250, 250, -13.5: 100, 14.9, 12.5), (420, 416, -38: 30, 4.4),
// (370, 371, -32: 35, 4.7).
// Plate -2.0, -3.7, +7.4 %; screen +5.8, -18.0, +15.2 %; gm -2.6 %.
// kvb 24 assumed.
PowerTube tube_el34() noexcept { return tube(9.787, 1.5, 1259.0, 2651.0, 126.9, 24.0, Origin::Sourced); }

// EL84, "R.F. output pentode" data sheet (docs.rs-online.com,
// f82a/0900766b8059c970.pdf), class A: (250, 250, -7.3: 48, 5.5, 11.3),
// with its mu g1-g2 of 19. Under 0.1 % there, which proves little: one point
// cannot check a fit. kp and kvb assumed, hence doubtful.
PowerTube tube_el84() noexcept { return tube(19.27, 1.352, 634.3, 2457.0, 201.7, 30.0, Origin::Doubtful); }

// KT88, class A, figures as quoted from two makers' sheets:
// (250, 250, -15: 140, 3, 11.5), (400, 225, -16.5: 87, 4, 11.5).
// Plate +0.2, +1.5 %; screen +46.9, -32.0 % (the two do not agree under one
// screen law, and both are given as approximate); gm +6.0, -8.1 %.
PowerTube tube_kt88() noexcept { return tube(7.778, 1.49, 1482.0, 16100.0, 123.5, 16.0, Origin::Sourced); }

}  // namespace sonora::dsp
