// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words and the arithmetic of the banded panel (docs/design/
// multiband-faceplate.md sections 1 and 3.1, ADR-0308): the Hz text of a
// crossover and of a band's span, a typed frequency read back, and the
// limits a crossover keeps against its neighbours. No Qt, so a test checks
// every rule without a window.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace sonora::ui {

// The strip shows 20 Hz to 20 kHz; these are the fixed ends of band 1 and
// of the last band.
constexpr double kBandAxisLo = 20.0;
constexpr double kBandAxisHi = 20000.0;
// A third of an octave between neighbouring crossovers; the plug-in clamps
// to the same ratio when it reads them.
constexpr double kBandMinRatio = 1.26;

// "150 Hz" below 1000, "1.0 kHz" to 9999, "16 kHz" from 10000.
std::string band_hz_text(double hz);
// "20-150 Hz", "150 Hz-1.0 kHz", "1.0-5.0 kHz": the unit once when both
// edges share it. ASCII hyphen.
std::string band_span_text(double lo, double hi);
// "150", "1.2k", "1200 Hz", "1.2 kHz", "1,2k". False for anything else or a
// value that is not above zero.
bool parse_band_hz(const std::string& text, double& hz);

// Where each band takes its colour from the four in the theme (index 0 LOW
// .. 3 HIGH): the first band is always LOW and the last HIGH, so HIGH keeps
// its violet when 3 bands become 4.
int band_colour_slot(int band, int count);

struct HzRange {
    double lo = 0.0;
    double hi = 0.0;
};

// What crossover `i` may take: its own parameter range, kept a third of an
// octave above its lower neighbour and below its upper one. `now` holds the
// active crossovers; `own` their parameter ranges. An empty range (ranges
// that cannot both be honoured) comes back as the crossover's present value,
// so nothing moves.
HzRange crossover_limits(const std::vector<double>& now, const std::vector<HzRange>& own, std::size_t i);

// The crossovers as the plug-in runs them, whatever was written: each at least
// 2^(1/3) above the one before (multiband.h, order_crossovers). A knob, a
// preset or an old session can hold x2 under x1; the panel draws what is heard.
std::vector<double> ordered_crossovers(std::vector<double> hz);

double clamp_crossover(const std::vector<double>& now, const std::vector<HzRange>& own, std::size_t i, double hz);

}  // namespace sonora::ui
