// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's proposal as a Mix Assistant plan (ADR-0379 §2, §6).
// Rendered (proposal.render.rendered()): a new track "Gtr Match" with the
// rendered WAV as its source and one region, playing to the guitar strip's
// output, the guitar strip muted (kept, never written), and the layers fed
// from the new track; the AS EQ bell chain is then only a preview and is not
// planned. Not rendered: the corrective AS EQ on the guitar strip and the
// layers fed from it. A layer is an aux bus, a send at the layer's level,
// and AS EQ (band-pass and notch), AS Saturator and, when the width is not
// 100 %, AS Imager on it.
// Its members go out as one MixPlanApply, so the engine applies them as one
// Compound, one undo step, refused on a stale revision; no command of its own.
//
// A value past what the AS plugin's control reaches (the AS EQ low-pass
// stops at 1 kHz) is set to the nearest it reaches, with a note saying so.
// A proposal the session cannot take whole (no such strip, a bus of a layer's
// name already there, no free slot) is refused: half a rebuild sounds wrong.
//
// Control thread only: everything here allocates.
#pragma once

#include <cstdint>
#include <string>

#include "sonora/api/guitar_rebuild.h"
#include "sonora/api/mix_assist.h"
#include "sonora/mix_planner.h"
#include "sonora/model/model.h"
#include "sonora/model/plan.h"

namespace sonora {

inline constexpr const char* kEqUri = "urn:sonora:native:eq";
inline constexpr const char* kSaturatorUri = "urn:sonora:native:saturator";
inline constexpr const char* kImagerUri = "urn:sonora:native:imager";

// The rendered WAV as the caller read its header: where it starts on the
// timeline, its channels and length. Apply checks the file again.
struct RenderedFile {
    model::Frames position = 0;
    std::uint16_t channels = 2;
    model::Frames length = 0;
    bool floating = true;
};

// `target` is the guitar strip: an audio track's id or an aux bus's. `out`
// is labelled kMixAssistLabel at `at`'s revision. False, with `why`, for a
// proposal that does not validate or that the session cannot take whole,
// and for a rendered one without `file`. `catalog` null: the native suite.
bool plan_guitar_rebuild(const model::Snapshot& at, model::Id target,
                         const api::RebuildProposal& proposal, model::Plan& out,
                         std::string& why, const RenderedFile* file = nullptr,
                         const PluginCatalog* catalog = nullptr);

// Every step's member, in order, as mix.plan.apply's argument.
bool plan_to_mix_apply(const model::Plan& plan, api::MixPlanApply& out, std::string& why);

}  // namespace sonora
