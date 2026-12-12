// SPDX-License-Identifier: GPL-3.0-or-later
//
// The strip filters as JSON (ADR-0371), shared by the session file and the
// operation codec: {"hp": {"on": .., "hz": .., "slope": ..}, "lp": {..}},
// written only when not the default so older bytes stay as they were.
#pragma once

#include <string>

#include "sonora/json/json.h"
#include "sonora/model/track_filters.h"

namespace sonora::model::detail {

json::Value track_filters_value(const TrackFilters& f);
// Empty on success, else why, with `where` the key path under "filters".
// The values must also be in range (track_filters_problem()).
std::string read_track_filters(const json::Value& v, TrackFilters& out, std::string& where);

}  // namespace sonora::model::detail
