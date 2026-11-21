// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which channel a plug-in level meter reads (ADR-0298, protocol 108), so an
// interface labels it "M", "L" or "R" instead of guessing from the count.
// A Left and a Right meter of the same PluginMeterKind are one stereo meter,
// drawn together, left first. Unspecified is what every meter was before 108
// and what every third-party plug-in stays: the interface then counts the
// meters of a kind (one = mono, two = left then right in slot order, more =
// named rows).
#pragma once

#include <cstdint>
#include <string>

namespace sonora::api {

struct PluginInfo;

// Append-only: wider layouts (surround) may come later.
enum class MeterChannel : uint32_t { Unspecified = 0, Mono = 1, Left = 2, Right = 3 };
constexpr uint32_t kLastMeterChannel = static_cast<uint32_t>(MeterChannel::Right);

// Why `p`'s meter channels cannot be sent, in words naming the plug-in, or ""
// when they can: a channel past kLastMeterChannel, or, for some kind, a
// count of Left meters unequal to its count of Right meters. One rule set for
// the wire decoder and the descriptor parser.
std::string meter_channel_problem(const PluginInfo& p);

}  // namespace sonora::api
