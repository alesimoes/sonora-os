// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Pitch editor can align sung notes to (ADR-0398 section 4): the
// session's tempo grid, or where another track's notes begin. Places are
// frames from the edited region's start. No Qt.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

// One choice of the ALIGN TO list. `find` may read audio: it holds copies and
// runs off the interface's thread. False with `why` when it cannot say.
struct AlignChoice {
    std::string name;
    double reach_ms = 150.0;  // a note further from every place is left alone
    std::function<bool(std::vector<uint64_t>& places, std::string& why)> find;
};

struct AlignSpan {
    model::Id region = 0;
    model::Frames position = 0;  // on the timeline
    model::Frames length = 0;
};

// The grid lines `step` ticks apart in every bar, over the span.
std::vector<uint64_t> grid_places(const model::SessionSettings& settings, const AlignSpan& span,
                                  model::Ticks step);

// Every grid, then every other audio track with something under the span.
std::vector<AlignChoice> align_choices(const model::Snapshot& session, const std::string& folder,
                                       const AlignSpan& span);

}  // namespace sonora::ui
