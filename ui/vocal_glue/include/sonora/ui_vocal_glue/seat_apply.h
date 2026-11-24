// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply for Seat (spec 5.6): the checked blocks as ordinary session
// operations in one Compound named "Vocal Glue: seat", so one Undo takes the
// whole proposal back and the session is as it was. Inserts on the lead
// (first free slots, in chain order), new aux returns "Glue Room" / "Glue
// Slap" with their insert and a send from the lead, and one eq bell on each
// bed track. No new operation type exists and nothing is hidden.
//
// Refusals are explicit and nothing is half applied: a plugin the catalog
// does not have, a parameter the plugin does not have, a track that is not
// in the session, or too few free slots refuse the whole Apply. A proposal
// aimed at a bus (the ducking) is refused: it needs a keyed bus, which this
// version does not write.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/vocal_glue_proposal.h"
#include "sonora/model/operations.h"
#include "sonora/ui_tone_match/tone_match_apply.h"

namespace sonora::ui_vocal_glue {

constexpr const char* kSeatApplyLabel = "Vocal Glue: seat";
constexpr const char* kHarmonyApplyLabel = "Vocal Glue: harmony";

// What the session has free on one track: insert slots and send slots.
struct TrackRoom {
    model::Id id = 0;
    std::string name;
    std::vector<std::uint8_t> free_inserts;
    std::vector<std::uint8_t> free_sends;
};

struct SeatSessionView {
    model::Id lead = 0;
    std::vector<TrackRoom> tracks;  // the lead and every bed track
};

struct SeatApplyPlan {
    model::Compound compound;
    std::vector<std::string> notes;  // what Apply did not do and the operator may
};

// `selected` is SeatModel::selected_proposal(). The report's bed-cut
// track_id is the track's model id in decimal.
bool build_seat_plan(const analyze::VocalGlueProposal& selected, ui_tone_match::PluginResolver& resolver,
                     const SeatSessionView& session, const std::function<model::Id()>& reserve_id,
                     SeatApplyPlan& out, std::string& why);

}  // namespace sonora::ui_vocal_glue
