// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strips that carry an insert chain (ADR-0244): every track with audio,
// every aux bus's return and the Master. Its own header so model.h and
// operations.h do not grow.
//
// An operation names a strip by id as EditAutomation does: a track's or an
// aux bus's id, or kMasterOutput (0) for the Master. The engine, which keys
// chains by id and keeps 0 for "none", names the Master's chain
// kMasterChain instead; that id never appears in a document.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::model {

enum class StripKind : std::uint8_t { Track, Bus, Master };

// The engine's id for the Master's chain: past every id a session hands out.
inline constexpr Id kMasterChain = ~Id{0};

// Where an insert sits: the strip, its index in EditState::tracks or
// EditState::buses (0 for the Master), and the insert's index in its list.
struct StripInsertAt {
    StripKind kind = StripKind::Track;
    std::size_t strip = 0;
    std::size_t index = 0;
};

// False when no strip holds `insert`.
bool find_strip_insert(const EditState& e, Id insert, StripInsertAt& at);

// The strips as an interface numbers them (ADR-0244): the tracks in display
// order, then the aux buses in display order, then the Master. The insert in
// slot `slot` of strip `index`, 0 when that strip has none there or there is
// no such strip.
Id strip_slot_insert(const EditState& e, std::size_t index, std::uint8_t slot);
// Where `insert` is in that numbering, and its slot. False when no strip
// holds it.
bool locate_strip_slot(const EditState& e, Id insert, std::size_t& index, std::uint8_t& slot);

// The list `at` names; `at` must come from find_strip_insert on `e`.
const std::vector<Insert>& strip_inserts(const EditState& e, const StripInsertAt& at);

// The id an operation names the strip by: a track's, a bus's, or
// kMasterOutput.
Id strip_op_id(const EditState& e, const StripInsertAt& at);

// The chain an aux return or the Master plays, as the engine's chain
// resolver and plugin host take a track's: stereo, the strip's inserts and
// name, no playlist, no lane. `id` is the bus's, or kMasterChain.
std::shared_ptr<const TrackEdit> bus_chain_track(const Bus& bus);
std::shared_ptr<const TrackEdit> master_chain_track(const EditState& e);

// Every strip with at least one insert, as such a TrackEdit: the tracks
// themselves (any insert, active or not), then the buses in display order,
// then the Master. What the plugin host walks.
std::vector<std::shared_ptr<const TrackEdit>> insert_chain_strips(const EditState& e);

}  // namespace sonora::model
