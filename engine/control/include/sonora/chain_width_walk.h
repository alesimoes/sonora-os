// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one width walk of an insert chain against what the probes say
// (ADR-0367): the live hosting (PluginHosting::desired_spec) and the
// offline render (RenderHosting::plan_chain) both run it, so a bounce or a
// stem of a widened track is what the session plays. Each insert is asked
// at the width its slot runs at, a widening one at its own channels
// (api::widening_run_channels). Control thread.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/chain_width.h"
#include "sonora/model/model.h"

namespace sonora {

struct WalkProbe {
    enum class State { Pending, Missing, Refused, Ok };
    State state = State::Pending;
    api::InsertShape shape;   // its ports and widen hint, refused ones included
    std::string reason;       // why the probe refused it
};

struct WalkStep {
    enum class Outcome { Run, Missing, Refused, Mismatch, SecondWiden };
    model::Id insert = 0;
    Outcome outcome = Outcome::Run;
    uint16_t channels = 0;    // what it runs at (Run), or the chain's width there
    std::string reason;       // Refused: the probe's
};

struct WidthWalk {
    bool complete = true;     // false: a probe still runs; the steps stop there
    std::vector<WalkStep> steps;
    model::Id widening = 0;   // the insert that made the chain stereo, 0 for none
    uint16_t out_channels = 1;
};

// `active`: the chain's active inserts in slot order. `probe(insert, w)`:
// what the probe at `w` channels says of it.
WidthWalk walk_chain_width(uint16_t track_channels, const std::vector<const model::Insert*>& active,
                           const std::function<WalkProbe(const model::Insert&, uint16_t)>& probe);

// The refusal a step names: "<what> was refused: ...", a plain channel
// mismatch, or the second widening insert of a mono chain.
std::string walk_refusal(const WalkStep& s, const std::string& what);

}  // namespace sonora
