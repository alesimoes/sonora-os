// SPDX-License-Identifier: GPL-3.0-or-later
//
// The side-width curve AS Bass Mono's faceplate draws (docs/plugins/as-bass-mono.md,
// plan as-bass-mono section 5): the analytic gain the processor applies to
// the side signal at a frequency, from the five parameter values only. It
// reads no audio and shares no state with the processor, so the picture can
// never be "live" in a way that lies about the sound; if the processor's
// slopes change, this file changes with them. Pure and Qt-free.
#pragma once

#include <string>

namespace sonora::ui {

struct BassMonoSettings {
    double mono_below_hz = 90.0;   // the crossover
    int slope_db = 12;             // 6, 12, 18 or 24 dB per octave, or kBassMonoClean
    double width_low_pct = 0.0;    // side gain below the crossover
    double width_high_pct = 100.0; // side gain above it
    bool clean_on_dial = false;    // Clean's -6 dB point at mono_below_hz (ADR-0388)
};

constexpr double kBassMonoMinHz = 20.0;
constexpr double kBassMonoMaxHz = 500.0;
constexpr double kBassMonoMaxPct = 200.0;
constexpr double kBassMonoTopDb = 6.0;     // the window's axis
constexpr double kBassMonoFloorDb = -36.0;
constexpr int kBassMonoSlopes = 5;
// The fifth slope step, "Clean" (ADR-0382 amendment 3), has no dB/oct figure.
constexpr int kBassMonoClean = 0;

// A slope from its switch step (0..4 -> 6, 12, 18, 24, kBassMonoClean); out of range clamps.
int bass_mono_slope_db(int step);

// The settings from the parameters' normalised positions (0..1), as the
// descriptor maps them: Mono Below log 20-500 Hz (norm = ln(f/20)/ln(25)),
// Width Low 0-100 % and Width High 0-200 % linear.
BassMonoSettings bass_mono_from_positions(double freq_pos, int slope_step, double low_pos, double high_pos,
                                          bool clean_on_dial = false);

// |G(f)| * 100 for a side signal, G = wL*LP + wH*HP at x = f / mono_below,
// the processor's one path (no blend, ADR-0382 amendment). Flat at the one
// value when both widths are equal (the sum is an all-pass). Not clamped; the
// window clamps what it plots.
double bass_mono_side_percent(const BassMonoSettings& s, double hz);

// The same as decibels, and the phase of G in degrees, -180..180: how far the
// side leads the untouched centre. At 180 left and right have changed places.
double bass_mono_side_db(const BassMonoSettings& s, double hz);
double bass_mono_side_degrees(const BassMonoSettings& s, double hz);

// Where the side is 6 dB under its level up high: the frequency below which
// the fold is heard. 0 when it never gets there (the low width is over half
// the high one).
double bass_mono_fold_hz(const BassMonoSettings& s);

// The shaded transition band is a hint, the same for every width: the
// crossover frequency divided and multiplied by this (4, 2.5, 2, 1.6; Clean 4).
double bass_mono_transition_ratio(int slope_db);

// "90.0 Hz", "120 Hz", "1.2 kHz": the readout of a frequency.
std::string bass_mono_hz_text(double hz);

}  // namespace sonora::ui
