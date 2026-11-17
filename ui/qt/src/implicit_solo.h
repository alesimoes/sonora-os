// Which strips a solo makes audible without being soloed themselves (ADR-0024
// section 4), worked out from the replica's solo flags, sends and outputs:
// the buses a soloed strip feeds, and what feeds a soloed bus. Pro Tools
// outlines these on the strips; the engine's rule (Session::process()) is
// the one this mirrors, so the outline never promises sound that is muted.
#pragma once

#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

struct ImplicitSolo {
    std::vector<bool> tracks;   // display order, as EditState::tracks
    std::vector<bool> buses;    // display order, as EditState::buses
};

ImplicitSolo implicit_solo(const model::Snapshot& s);

}  // namespace sonora::ui
