// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bounce-to-arrangement's planning half (ADR-0224 section 4): from the
// performance log the controller keeps, the loop passes each played span
// leaves in a window, and the compounds that write them onto each track's
// active playlist. Pure functions of their arguments: no document is
// changed here, so the planner is tested without an engine. Control thread
// only; these allocate.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/launch_controller.h"
#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora {

// A region as the controller resolved it for a cell: what the audio side
// plays (ResolvedClip) and what a bounce needs to write it back (its name
// and its sources). Shared and immutable, so a logged start keeps the
// snapshot that played even if the region is edited or re-assigned later.
struct ClipSource {
    ResolvedClip clip;
    std::string name;
    std::vector<model::SourceRef> channels;
};

// One event of the performance log. `source` is the clip a start played,
// as resolved when the event was pumped; null for a stop, and for a start
// whose clip the controller never resolved (it played nothing).
struct LoggedEvent {
    LaunchEvent event;
    std::shared_ptr<const ClipSource> source;
};

// Events a full ring lost between two pumps. They were newer than every
// event the ring held and older than every event pushed after the drain,
// so they lie in (after, before]; `before` stays kOpenEnd until the next
// event is logged.
struct LostEvents {
    static constexpr std::int64_t kOpenEnd = INT64_MAX;
    std::int64_t after = INT64_MIN;
    std::int64_t before = kOpenEnd;
    std::uint64_t count = 0;
};

// How many lost events may lie inside [from, to): every hole that overlaps
// it, counted whole, since where in the hole they fell is not known.
std::uint64_t events_lost_in(const std::vector<LostEvents>& holes, std::int64_t from,
                             std::int64_t to);

struct BouncePass {
    PlacedPass pass;
    std::shared_ptr<const ClipSource> source;
};

// Pairs each start with the next stop or start on its column, a span still
// open running to `to`, and cuts every span into passes with place_span().
// `tracks` columns; events on a column past it are ignored. In log order,
// track by track as the spans close.
std::vector<BouncePass> bounce_passes(const std::vector<LoggedEvent>& log, std::uint32_t tracks,
                                      std::int64_t from, std::int64_t to);

// The undo step's label (ADR-0224 section 4).
inline constexpr const char* kBounceLabel = "Launcher to Arrangement";

struct BouncePlan {
    // Applied in order. One unless the passes need more members than one
    // compound holds (model::kMaxCompoundMembers): a long performance is
    // written whole, as several steps, rather than refused.
    std::vector<model::Compound> compounds;
    std::uint32_t regions = 0;
    // Passes on a column the document has no audio track for.
    std::uint32_t skipped = 0;
};

// One PlaceRegion per pass on the active playlist of the track at the
// pass's display index, overwriting what is beneath. Ids rise from
// `document.next_id`, two per pass (the region, then the split id it may
// need). The passes of one span with a repeat in them form one clip group
// named after their first region, each pass's Region::loop its pass index
// (ADR-0052), as Loop Clip places them.
BouncePlan plan_bounce(const model::Snapshot& document, const std::vector<BouncePass>& passes,
                       std::size_t members_per_compound = model::kMaxCompoundMembers);

}  // namespace sonora
