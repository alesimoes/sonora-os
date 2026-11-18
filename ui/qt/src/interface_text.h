// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words the Interfaces panel, the input picker and the notices use for
// two or more audio interfaces (ADR-0289, protocol 102). No Qt here, so the
// wording is tested without a display.
//
// Naming rule (owner, 2026-11-16): numbers only. "Interface 2", "In 19";
// never a card name, a unit key or a device port. A unit the engine cannot
// find has no number, so it is named by its place in the list.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/device_set.h"
#include "sonora/api/state_interfaces.h"

namespace sonora::ui {

enum class InterfaceState { Master, Follower, Locked, Locking, Pinned, Lost };

std::string interface_name(uint32_t display_index);
const char* interface_state_key(InterfaceState s);
std::string interface_state_text(InterfaceState s);

// A lost entry wins, then the live lock word; without a live read a follower
// is only "Follower": the panel never invents a lock it was not told.
InterfaceState resolve_state(const api::InterfaceInfo& info, const api::InterfaceFields* live,
                             bool lost);

// "128 frames, 2.7 ms"; "-" for a rate of 0.
std::string frames_text(uint32_t frames, uint32_t rate);
std::string frames_text(int64_t frames, uint32_t rate);
// "+12.3 ppm", from the follower's ratio in parts per billion.
std::string drift_text(int32_t ratio_ppb);
// "0:03:12.480" from a master frame.
std::string clock_time_text(uint64_t frame, uint32_t rate);
// "Interface 2 lost at 0:03:12.480; the take is kept".
std::string lost_text(const api::InterfaceLoss& loss, uint32_t rate);
// The sentence of ClockDomain::arm_refusal, said from the live locks, so the
// panel can say why Record would be refused before the operator asks. Empty
// when every interface is locked or pinned. `live` is by display_index.
std::string arm_hint(const std::vector<api::InterfaceInfo>& interfaces,
                     const std::vector<api::InterfaceFields>& live);

// One interface's share of the flat Input 1..N / Output 1..N lists, which the
// engine lays end to end by display_index (ADR-0289 section 4.1).
struct IoRange {
    uint32_t display_index = 0;
    uint32_t first = 0;   // from 0
    uint32_t count = 0;
};
std::vector<IoRange> io_ranges(const std::vector<api::InterfaceInfo>& interfaces, bool inputs);
// The interface that owns flat channel `index` (from 0), 0 when none does.
uint32_t io_owner(const std::vector<IoRange>& ranges, uint32_t index);

// "Missing interface 2": a unit without a number, named by its place.
std::string unassigned_label(const api::UnassignedTracks& u, std::size_t place);
// Why those tracks have no input: shown beside each of them until it returns.
std::string unassigned_reason(const api::UnassignedTracks& u, std::size_t place);

}  // namespace sonora::ui
