// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply (docs/design/guitar-rebuild.md 5.7, ADR-0379 section 2): the proposal
// as ordinary model operations, the members of one mix.plan.apply. The engine
// applies them as one Compound, so one undo step, and refuses the whole
// request when the session moved past the revision they were built on.
//
// The members are, in order: an AS EQ insert on the guitar bus for the
// corrective bands; per layer an AddBus, an AddSend at `send_db` from the
// guitar bus, an AS EQ (band-pass, plus a bell for the notch), an AS Saturator
// at `drive_db` and, only when width is not 100 %, an AS Imager. The values are
// the proposal's own, none is changed on the way.
//
// With a rendered match (proposal.render, ADR-0379 section 6) the members are
// a new audio track playing the rendered file where the guitar bus plays (an
// AddTrack, the AddSource paired with its PlaceRegion, a SetOutput) and the
// layers are fed from that track; the corrective bells are not added, because
// the render already holds them (they are a preview). The guitar bus itself is
// left as it is: muting it is SetBusMix, which is not undoable, so the window
// says so rather than let one undo step lie. Nothing is half applied: a
// plugin the catalog lacks, a parameter it lacks, a band the AS EQ cannot hold
// or a strip with too few free slots refuses the whole request, saying why.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/guitar_rebuild.h"
#include "sonora/model/operations.h"
#include "sonora/ui_tone_match/tone_match_apply.h"

namespace sonora::ui_guitar_rebuild {

using ui_tone_match::PluginResolver;

// The guitar bus as the session has it now.
struct GuitarBus {
    model::Id id = 0;   // a bus's id names its strip for inserts and sends
    std::string name;
    std::uint16_t channels = 2;
    std::vector<std::uint8_t> free_inserts;   // empty insert slots, in order
    std::vector<std::uint8_t> free_sends;     // empty send slots, in order
    std::vector<std::string> bus_names;       // every bus in the session
    model::Id output = model::kMasterOutput;  // where the bus plays; the render track plays there too
    // The rendered file (ADR-0379 section 6), read by the caller from the file
    // itself: it must exist and open with these values.
    std::uint64_t render_frames = 0;
    std::uint16_t render_channels = 2;
    std::uint64_t render_position = 0;   // the file's time reference: where the bounce began
    bool render_floating = true;         // false: an integer file, planned as Int24
    // The bus's mix now: a rendered match mutes the bus (kept, under the
    // match), and SetBusMix replaces every value, so the rest is carried over.
    model::BusMix mix;
};



bool build_rebuild_members(const api::RebuildProposal& p, const GuitarBus& bus, PluginResolver& resolver,
                           const std::function<model::Id()>& reserve_id, std::vector<model::Operation>& out,
                           std::string& why);

// op_codec bytes of each member, in order, for MixPlanApply::members.
bool encode_members(const std::vector<model::Operation>& ops, std::vector<std::string>& out, std::string& why);

}  // namespace sonora::ui_guitar_rebuild
