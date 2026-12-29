// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tonal Trim "Match" mode (plan tonaltrim.match_mode): the sizes of the
// static timbre match. Unlike the adaptive mode (config.h, 24 ERB bands, a
// 256-tap FIR rebuilt every hop) Match steers the long-term spectrum to a
// target point by point, on a dense log-frequency grid, through one fixed
// linear-phase FIR of 8192 taps or more: the timbre moves, the notes do not.
//
// Measured design (the finisher point-resolution study): the match band is
// 80 Hz .. 6 kHz; the effective smoothing is max(1/48 octave, 20 Hz), about
// 165 independent points; the control grid is 1/96 octave, 598 points; the
// FIR resolves rate / taps = 5.9 Hz at 48 kHz. A mix-level variant needs a
// grid of 5000 points or more over 20 Hz .. 20 kHz: the grid is a MatchGridSpec,
// not a literal, so that variant is a different spec, not different code.
// Neutral C++17 (ADR-0008); nothing here is called from an audio thread
// except the plain arithmetic.
#pragma once

#include <cstdint>
#include <vector>

namespace sonora::tonaltrim {

// Smoothing of the measured spectrum: a window of max(1/48 octave, 20 Hz)
// around every grid point. The same two numbers as width() in
// tools/timbre_match.py, which writes the target: change both or neither.
// 20 Hz (owner, 2026-12-24; it was 10) is still far below the 65 Hz spacing
// of the harmonics of a drop-C guitar's lowest note, so a point reads timbre,
// not pitch, while the long-term average spreads the notes themselves.
inline constexpr double kMatchSmoothOctaves = 1.0 / 48.0;
inline constexpr double kMatchSmoothMinHz = 20.0;

struct MatchGridSpec {
    double low_hz;
    double high_hz;
    std::uint32_t points_per_octave;
    // The smoothing in octaves, never under kMatchSmoothMinHz: one width under
    // `smooth_corner_hz` (0: none), another from there up.
    double smooth_corner_hz = 0.0;
    double smooth_low_octaves = kMatchSmoothOctaves;
    double smooth_octaves = kMatchSmoothOctaves;
    // Points under this are only ever cut (0: none).
    double cut_only_below_hz = 0.0;
    // The gain curve is a moving average over (points / this), at least 3, odd.
    std::uint32_t smooth_divisor = 60;
    // Level match by the weighted mean of the difference in dB (every octave
    // counts the same) instead of by mean power: over 20 Hz .. 20 kHz the bass
    // holds nearly all the power, and matching it shifts the whole curve into
    // the range ceiling.
    bool level_by_db = false;
};

// The guitar-track grid: 80 Hz .. 6 kHz, 1/96 octave.
inline constexpr MatchGridSpec kGuitarMatchGrid = {80.0, 6000.0, 96};
// The mix finisher's grid (`match_band` Mix): 20 Hz .. 20 kHz at 512 points
// per octave is 5103 points, over the 5000 the owner asked for. Its gain average is about
// 1/24 octave: the guitar divisor would blur a mix to 1/6 octave.
inline constexpr MatchGridSpec kMixMatchGrid = {20.0, 20000.0, 512, 0.0, kMatchSmoothOctaves, kMatchSmoothOctaves,
                                                0.0,  240,     true};
// The most points any grid may have (the target slot's capacity).
inline constexpr std::uint32_t kMatchMaxGridPoints = 6144;

// Outside the band the gain fades to 0 dB over this many octaves, starting
// at the band edge divided (or multiplied) by this ratio: no cliff.
inline constexpr double kMatchFadeRatio = 1.4;
inline constexpr double kMatchFadeOctaves = 0.485;
// MatchParams::low_hz / high_hz that cut nothing.
inline constexpr double kMatchNoLowHz = 20.0;
inline constexpr double kMatchNoHighHz = 20000.0;

// Notes, not timbre (plan test "notes not copied"): a point whose measured
// level stands more than a few dB off the mean level of the octave around it
// is a partial or a gap between partials of a held note (a 65 Hz harmonic
// series resolves at 10 Hz), not a resonance. Its weight in the match falls
// as 1 / (1 + (d / kMatchTonalGuardDb)^kMatchTonalGuardPower) with d the
// distance in dB, and the octave mean is used instead. In an offline model
// of this maths (numpy, a 65 Hz series against a flat target) the gains stay
// within +0.3 / -1.15 dB over 650 Hz .. 5.5 kHz, against up to +12 dB (the
// clamp) without the guard; a point 1 dB off its octave keeps 99.6 % of it.
inline constexpr double kMatchTonalGuardDb = 2.5;
inline constexpr int kMatchTonalGuardPower = 6;
// The reference window, in octaves, centred on the point.
inline constexpr double kMatchTonalGuardOctaves = 1.0;
// The guard is for a short measurement only (ADR-0385, amendment 1). On a
// long one the notes have moved and what still stands off the octave's mean
// is the track's own timbre (a cabinet's notch, a resonance), which is the
// thing to match: with the guard always on, nothing narrower than an octave
// and deeper than about 3 dB was ever corrected. Full up to the first time,
// fading to none at the second (seconds of measured signal).
inline constexpr double kMatchGuardFullSeconds = 9.0;
inline constexpr double kMatchGuardOffSeconds = 11.0;

// Learn, then hold (ADR-0385, amendment 1). Nothing is designed before this
// much signal has been measured: until then the FIR is flat, so a short clip
// or a bounce that starts mid-song is never worse than no plugin. Less than
// this measures the riff being played, not the instrument.
inline constexpr double kMatchLearnMinSeconds = 8.0;
// Once settled, a new FIR only for a gain that has drifted this far: the mean
// of ever more signal moves ever less, and a 0.1 dB step is not worth a swap.
inline constexpr double kMatchSettledStepDb = 0.1;
// A frame this far under the loudest frame measured so far is a rest, hiss
// or a tail, and is not learned from (the absolute floor, kSilencePower,
// still applies): -25 dB in power. A frame this far OVER everything before it
// says that everything before it was such a rest: the learning starts again.
inline constexpr double kMatchGateRatio = 0.0031622776601683794;

// Level (plan native-finishers-v2, 5.1). The loudness the curve must keep is
// not all inside the band, so what the signal holds outside it is measured in
// these zones: far below, the fade below, the fade above, far above. In a fade
// the gain is on average half the edge's.
inline constexpr std::uint32_t kMatchOutsideZones = 4;
// The most a zone may hold against the band (a power ratio, 40 dB).
inline constexpr double kMatchMaxOutside = 10000.0;
// A reference is taken to reach a band edge it misses by less than this.
inline constexpr double kMatchCoverSlackOctaves = 1.0 / 12.0;
// Inside the edge of what a reference covers, the match comes in over this.
inline constexpr double kMatchCoverFadeOctaves = 0.25;
// Less than this in common with the band says nothing of a timbre: no match.
inline constexpr double kMatchMinCoverOctaves = 1.0;

// Work units (butterflies, bins, ...) one step() of the engine may spend; the
// engine steps once per half convolver block (128 samples at 256).
inline constexpr std::uint32_t kMatchSliceUnits = 4096;

inline constexpr double kMatchMinRangeDb = 0.5;
// Owner, 2026-12-24: up to 18 dB, 12 by default (it was 12 and 6). The range
// is the only ceiling on a point's gain; there is no second one.
inline constexpr double kMatchMaxRangeDb = 18.0;
inline constexpr double kMatchDefaultRangeDb = 12.0;
inline constexpr double kMatchMinAverageSeconds = 1.0;
inline constexpr double kMatchMaxAverageSeconds = 600.0;
// How much signal is learned before the measurement is held (never less
// than kMatchLearnMinSeconds): a few seconds of a loud chord must not set it.
inline constexpr double kMatchDefaultAverageSeconds = 30.0;
inline constexpr double kMatchMinUpdateSeconds = 0.25;
inline constexpr double kMatchMaxUpdateSeconds = 30.0;
inline constexpr double kMatchDefaultUpdateSeconds = 2.0;

// Number of points of a grid: int(octaves * points_per_octave) + 1.
std::uint32_t match_grid_size(const MatchGridSpec& spec) noexcept;
// The grid's frequencies, geometric from low to high inclusive. Allocates.
bool build_match_grid(const MatchGridSpec& spec, std::vector<double>& hz);

// Everything sized from the sample rate.
struct MatchGeometry {
    double rate = 48000.0;
    std::uint32_t analysis_n = 16384;  // Hann STFT: <= 3 Hz bins at 48 kHz
    std::uint32_t hop = 8192;          // analysis every half frame
    std::uint32_t taps = 8192;         // linear-phase FIR length
    std::uint32_t partition = 256;     // the convolver's block
    // taps / 2: the FIR's centre. The convolver itself adds none (Gardner's
    // zero-delay head, dsp/convolver.h), so this is the whole latency, exact.
    std::uint32_t latency = 4096;
};

// False for a rate outside 8 kHz .. 384 kHz. taps and analysis_n are the
// power of two nearest their 48 kHz value scaled with the rate (so the
// resolution in Hz is about the same at any rate), never under 8192 / 16384.
bool make_match_geometry(double rate, MatchGeometry& out) noexcept;

}  // namespace sonora::tonaltrim
