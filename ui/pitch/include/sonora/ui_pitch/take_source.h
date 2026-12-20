// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which audio the editor must analyse for a region (ADR-0360 section 6). A
// region that plays a tuned copy has an edit list beside the copy naming the
// original: the editor shows the original with the saved notes, so tuned audio
// is never tuned again.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/pitch_tune.h"

namespace sonora::ui_pitch {

struct TakeSource {
    std::string path;     // relative to the session folder
    uint64_t start = 0;   // first frame of it to analyse
    uint64_t length = 0;  // frames
    bool tuned = false;   // the region plays a tuned copy
    std::vector<api::TuneNote> saved;
};

// `source_path` is the region's source as the session names it. False with
// `why` when there is an edit list that cannot be trusted or whose original is
// gone: analysing the copy instead would silently stack one tune on another.
bool resolve_take(const std::string& session_dir, const std::string& source_path,
                  uint64_t source_offset, uint64_t length, TakeSource& out, std::string& why);

// A cheap pass for the menu: is this one pitched voice at all? False with
// `why` for the operator.
bool sounds_pitched(const std::vector<float>& mono, uint32_t rate, std::string& why);

// Whether an edit list sits beside this source (the badge).
bool is_tuned_source(const std::string& session_dir, const std::string& source_path);

// Name of the edit list beside a source, so a caller above ui/pitch need not
// reach common/pitch for it.
std::string edit_list_name(const std::string& source_path);

}  // namespace sonora::ui_pitch
