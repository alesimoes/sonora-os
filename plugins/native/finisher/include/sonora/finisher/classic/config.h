// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Finisher: the adaptive last stage of the master, and its per-track
// variant for one instrument. It is built on Tonal Trim's blocks (ADR-0333:
// the fixed hop grid, the 24 ERB bands, the decider, the linear-phase FIR)
// and adds what a "finish" needs beyond a +/-3 dB trim: a wider, still
// bounded spectral correction, an air lift when the source is muffled, a
// per-band Mid/Side width correction, an L/R balance correction and a gentle
// programme-relative compressor.
//
// Every correction is FEED-FORWARD: it is decided from the input's own
// analysis, never from the output, so nothing here can hunt or oscillate,
// and every one has a hard ceiling stated below. Neutral C++17 (ADR-0008);
// nothing in this header allocates.
#pragma once

#include <array>
#include <cstdint>

#include "sonora/rt.h"
#include "sonora/tonaltrim/config.h"

namespace sonora::finisher {

inline constexpr std::uint32_t kBands = tonaltrim::kBands;
using BandArray = std::array<double, kBands>;

// --- the ceilings (the "safe limits" of every corrector) -------------------
// The spectral corrector: twice Tonal Trim's 3 dB. A source further than
// this from its target is a mix problem; the tips engine says so instead.
inline constexpr double kMaxRangeDb = 6.0;
inline constexpr double kMinRangeDb = 0.5;
// The air shelf (>= 8 kHz at full weight) on a muffled source.
inline constexpr double kMaxAirDb = 4.0;
// Whatever the stages add up to, no band of the Mid curve moves further.
inline constexpr double kMaxTotalDb = 8.0;
// The Side curve relative to the Mid one, per band.
inline constexpr double kMaxSideDb = 3.0;
// No boost under kNoBoostHz, in any profile, setting or target, Mid or
// Side, and a gentle rise of the allowed boost (the square of the log-f
// position times the Range) up to kBoostFullHz. Cuts pass. Owner,
// 2026-12-08: the Finisher "adds 20, 30 ... up to about 60 Hz", which on a
// master is rumble and headroom, never polish (ADR-0356 section 9). The
// bands are clamped here; the FIR's own guard (tonaltrim fir_applier.h,
// limit_low_boost) holds what is realised, since the window spreads a
// boost at 81-215 Hz down to DC.
inline constexpr double kNoBoostHz = 60.0;
inline constexpr double kBoostFullHz = 100.0;
double low_boost_ceiling_db(double hz, double range_db) noexcept SONORA_RT;
// The L/R balance correction, split evenly between the two channels.
inline constexpr double kMaxBalanceDb = 3.0;
// The compressor's deepest gain reduction, whatever the profile says.
inline constexpr double kMaxGainReductionDb = 6.0;

// Ambience at 100 %: the Side (where the reverberation and the room of a
// mix live) lifted this much above kAmbienceFromHz. No reverberation is
// added: a master's last stage does not invent a space.
inline constexpr double kMaxAmbienceDb = 2.0;
inline constexpr double kAmbienceFromHz = 300.0;
// Below this centre the Side is never lifted (a wide low end does not
// survive mono or vinyl); it may still be narrowed.
inline constexpr double kMonoSafeHz = 120.0;
// Openness compares the bands at and above kAirFromHz with the mid range.
inline constexpr double kAirFromHz = 4000.0;
inline constexpr double kAirFullHz = 8000.0;
inline constexpr double kMidLoHz = 250.0;
inline constexpr double kMidHiHz = 2000.0;
// A high range this far under the mid range (re the target) before the air
// shelf starts: under it the tonal corrector alone is the right tool.
inline constexpr double kAirDeadZoneDb = 1.5;
// Width and balance correct only past these differences (no chatter).
inline constexpr double kWidthDeadZoneDb = 1.0;
inline constexpr double kBalanceDeadZoneDb = 0.5;
// A Side this far under the Mid in a band is a mono source there: lifting
// it would lift noise, so the band's width is left alone.
inline constexpr double kMonoBandDb = -40.0;

// The Master's linear-phase FIR, in hops (config.cpp, lengthen_fir): 1024
// taps at 48 kHz, so the bands under 200 Hz are realised, not smeared.
inline constexpr std::uint32_t kMasterFirTapsPerHop = 8;

enum class Quality : std::uint8_t { Live = 0, High = 1 };
// Master: Mid/Side filtering, width, balance. Track: one curve for both
// channels from one analysis of their sum, decided a quarter as often: the
// light variant that sits on every instrument.
enum class Variant : std::uint8_t { Master = 0, Track = 1 };

// The compressor's law, from the profile. The threshold is relative to the
// programme's own 3 s level, so the same setting acts alike on a quiet and
// on a loud source and a steady signal is never reduced.
struct DynamicsSpec {
    double threshold_db = 6.0;  // over the programme level
    double ratio = 1.5;         // at Dynamics 100 %
    double attack_ms = 30.0;
    double release_ms = 250.0;
    double max_gr_db = 4.0;
};

// What a profile gives the audio thread: plain numbers, copied by value.
struct ProfileRt {
    BandArray target_db{};  // spectral target re pink noise (shape only)
    BandArray side_db{};    // target Side-over-Mid level per band (dB)
    double low_hz = 30.0;   // the profile's own band limits
    double high_hz = 16000.0;
    double tonal_weight = 0.8;  // 1 = slow shape only, 0 = short peaks only
    double air_max_db = 3.0;
    DynamicsSpec dynamics;
};

struct Params {
    double depth = 0.6;      // 0 .. 1: scales the spectral correction
    double range_db = 4.0;   // kMinRangeDb .. kMaxRangeDb
    double speed = 1.0;      // 0.5 .. 4
    double low_hz = 30.0;    // the user's limits, intersected with the profile's
    double high_hz = 16000.0;
    double open = 0.5;       // 0 .. 1: the air shelf on a muffled source
    double dynamics = 0.3;   // 0 .. 1: scales the profile's ratio
    double width = 0.5;      // 0 .. 1: per-band Mid/Side correction (Master)
    double ambience = 0.0;   // 0 .. 1: lifts the Side above 300 Hz (kMaxAmbienceDb)
    double balance = 1.0;    // 0 .. 1: L/R balance correction (Master)
    ProfileRt profile;
};

// Clamps every field into its range and replaces a non-finite one by the
// default, so nothing a host or a file sends can lift a ceiling.
Params sanitize(const Params& p) noexcept SONORA_RT;

// How the work is spread over the fixed hops. `period` hops make one cycle:
// each channel is analysed once and each curve redesigned once per cycle,
// on different hops when period > 1, so no single hop carries all of it
// (the ADR-0011 3.5 figure is the worst block, not the mean).
struct Plan {
    tonaltrim::Geometry geo;
    std::uint32_t period = 1;
    std::uint32_t channels = 2;
    // Not "slots": that is a keyword to Qt, whose code includes this header.
    std::uint32_t curves = 1;    // FIR curves: 2 = Mid and Side
    std::uint32_t analyses = 1;  // analysis FFTs per cycle
    bool mid_side = false;
};

// False for an unsupported rate or channel count (1 or 2).
bool make_plan(double rate, std::uint32_t channels, Quality quality, Variant variant, Plan& out) noexcept;

}  // namespace sonora::finisher
