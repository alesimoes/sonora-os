// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analyser's fake for Guitar Rebuild (ADR-0379): a fixed, valid
// proposal in the shape of the owner's manual experiment (corrective EQ,
// a body layer, a presence layer with a notch and width), so the interface
// and engine slices can test against the contract before the analyser
// exists. Apply needs no fake of its own: it is mix.plan.apply, which
// FakeEngine already answers.
#pragma once

#include "sonora/api/guitar_rebuild.h"

namespace sonora::api::testing {

RebuildProposal fake_rebuild_proposal();

}  // namespace sonora::api::testing
