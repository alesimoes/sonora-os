// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Loudness' Reference view (ADR-0419, protocol 135): the live mix as an
// average spectrum, and what each source of the Master holds of it. The
// engine measures while asked to; an interface compares with its references.
//
//   Command "balance.analysis.set"    argument "on" or "off". Off at engine
//       start, and when the last client leaves. Off keeps what was measured:
//       on again goes on from it.
//   Command "balance.analysis.reset"  no argument: the averages start again.
//
// BalanceSpectra is its own message, about kBalanceEventsPerSecond times a
// second while on. The grid is common/spectral_match's band_curve.h, which
// this module may not include; engine/control asserts that the two agree.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sonora::api {

struct CommandRequest;

inline constexpr const char* kCommandBalanceAnalysisSet = "balance.analysis.set";
inline constexpr const char* kCommandBalanceAnalysisReset = "balance.analysis.reset";

struct SetBalanceAnalysis {
    bool enabled = false;
};
struct ResetBalanceAnalysis {};

std::string encode_balance_analysis(const SetBalanceAnalysis& set);
// False, with `why`, for anything but "on" and "off".
bool decode_balance_analysis(const std::string& text, SetBalanceAnalysis& out, std::string& why);
CommandRequest balance_analysis_request(const SetBalanceAnalysis& set);
CommandRequest balance_reset_request(const ResetBalanceAnalysis& reset);

// Point i is 30 * 2^(i/12) Hz: 30 Hz to 15.36 kHz.
inline constexpr std::size_t kBalancePoints = 109;
// Direct feeders of the Master sum; past it the shares are refused.
inline constexpr std::size_t kMaxBalanceSources = 31;
// Audio frames from one averaged window to the next, at any sample rate:
// BalanceSpectra::frames * kBalanceHopFrames / Hello::sample_rate is seconds.
inline constexpr uint32_t kBalanceHopFrames = 8192;
inline constexpr uint32_t kBalanceEventsPerSecond = 4;

using BalanceCurve = std::array<double, kBalancePoints>;

// Append-only enum.
enum class BalanceState : uint32_t {
    Running = 0,
    Stopped = 1,          // the transport is stopped: the averages stand still
    PausedSolo = 2,       // a track or bus is soloed: likewise
    PausedRecording = 3,  // a take is open: nothing is measured
    TooManySources = 4,   // over kMaxBalanceSources: `sources` is empty,
                          // `master` goes on
};
inline constexpr uint32_t kLastBalanceState = static_cast<uint32_t>(BalanceState::TooManySources);

// Append-only enum. An aux return is a bus of the document.
enum class BalanceSourceKind : uint32_t { Bus = 0, Track = 1 };
inline constexpr uint32_t kLastBalanceSourceKind = static_cast<uint32_t>(BalanceSourceKind::Track);

struct BalanceSource {
    BalanceSourceKind kind = BalanceSourceKind::Bus;
    uint64_t strip_id = 0;   // the bus's or track's model id
    BalanceCurve power{};
};

// Every power is |L|^2 + |R|^2 in the 1/3 octave around its point, linear
// (a full-scale sine on one side is 0.5), the mean over the `frames` windows
// since the reset. So the mean over the last windows only is
// (b.power * b.frames - a.power * a.frames) / (b.frames - a.frames) for two
// messages of one generation.
struct BalanceSpectra {
    uint32_t generation = 0;   // moves whenever the averages start again
    uint64_t frames = 0;       // windows averaged; 0: every power is 0
    BalanceState state = BalanceState::Stopped;
    uint32_t dropped_blocks = 0;   // audio blocks lost since the reset
    BalanceCurve master{};         // after the Master's chain and fader
    // Post-fader, before the Master's chain; empty until the engine measures
    // sources (plan loudness-reference-curve, PR 2) and in TooManySources.
    std::vector<BalanceSource> sources;
};

}  // namespace sonora::api
