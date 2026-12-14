// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which tracks hold pitch edits: a region of the playing playlist whose source
// is a tuned copy (ADR-0360). Read from the session and its folder; no model or
// session-format field says it.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

// Whether the source at this session-relative path is a tuned copy.
using TunedSource = std::function<bool(const std::string& path)>;

std::vector<int> tuned_tracks(const model::Snapshot& session, const TunedSource& tuned);

// The region of `track` to reopen: `selected` if it is one with edits, else
// the first that is; kNoId when the track has none.
model::Id tuned_region(const model::Snapshot& session, int track, model::Id selected,
                       const TunedSource& tuned);

}  // namespace sonora::ui
