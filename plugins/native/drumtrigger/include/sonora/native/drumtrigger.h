// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger (ADR-0400): finds each kick or snare hit on a track and
// plays a hit of the user's kit on top of it, or in its place.
//
// Timing. The sample lands on the hit, anchor on anchor
// (dsp/drum_anchor.h), to a fraction of a sample. That needs the hit before
// it is heard, so `timing` is Aligned by default and the plugin reports its
// look-ahead as latency, which the host compensates: the track, the sample
// and the rest of the session stay together. The look-ahead is the sum of
// four things that all have to fit, in every setting:
//   kDecidePreMs   the detector may fire this long after the anchor
//   kDecidePostMs  the attack it must see to place and accept the hit
//   kMaxLeadMs     a sample may start this long before its own anchor
//   kMaxOffsetMs   `offset` may ask for the sample this much earlier
// Live is the explicit choice for playing through the plugin: no latency, and
// the sample sounds when the hit is detected, so it is always a little late.
//
// No kit, a kit that does not load, or a kit without the chosen drum: the
// track passes untouched at any `mix`, delayed by latency() and nothing else.
//
// The kit is the file slot "kit". What is here now is the contract (slice
// S0): the parameter table, the meters, the slot, the latency, and a
// processor that passes the track dry. The detector and the player are S2.
#pragma once

#include <cmath>
#include <cstdint>
#include <memory>

#include "sonora/dsp/drum_anchor.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace drumtrigger {

// Append-only, like every parameter table.
enum : std::uint32_t {
    kBypass = 0,
    kDrum,
    kThreshold,
    kReject,
    kRetrigger,
    kKeyMode,
    kDynamics,
    kRefLevel,
    kMix,
    kOffset,
    kPolarity,
    kTune,
    kLength,
    kLevel,
    kTiming,
    kListen,
    kParamCount,
};

enum class KeyMode : std::uint8_t { Off, Veto, Trigger };
enum class Timing : std::uint8_t { Live, Aligned };
enum class Listen : std::uint8_t { Off, Sample, Rejected, Key };

enum : std::uint32_t {
    kMeterIn = 0,
    kMeterKey,
    kMeterHitLevel,         // dBFS of the last hit
    kMeterHitKind,          // HitKind of the last hit
    kMeterHitCount,         // hits seen since reset(), of every kind; wraps at kHitCountWrap
    kMeterSuggestOffset,    // ms for `offset`, what Align would write
    kMeterSuggestPolarity,  // 0 +, 1 -
    kMeterOut,
    kMeterCount,
};

enum class HitKind : std::uint8_t { None, Triggered, BelowThreshold, Leakage, TooSoon };

// Meters are floats: a count stays exact well below this.
constexpr std::uint32_t kHitCountWrap = 1u << 20;

constexpr double kDecidePreMs = dsp::kAnchorPreMs;
constexpr double kDecidePostMs = dsp::kAnchorPostMs;
constexpr double kMaxOffsetMs = 5.0;
constexpr double kSampleLeadMs = 4.0;  // drumkit::kMaxLeadMs; the contract test holds them equal
constexpr double kAlignedMs = kDecidePreMs + kDecidePostMs + kSampleLeadMs + kMaxOffsetMs;  // 15

// The latency Aligned reports, in samples. The same with and without a kit,
// so loading one moves nothing.
inline std::uint32_t aligned_latency(double sample_rate) noexcept {
    return static_cast<std::uint32_t>(std::ceil(kAlignedMs * 1e-3 * sample_rate));
}

const Descriptor& descriptor() noexcept;

}  // namespace drumtrigger

std::unique_ptr<ProcessorBase> make_drumtrigger();

}  // namespace sonora::native
