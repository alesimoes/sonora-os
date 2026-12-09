// SPDX-License-Identifier: GPL-3.0-or-later
//
// What an Apply did, said by place: "Track Vox: fader -3.2 dB (from 0.0 dB)",
// "Track Vox: insert slot A = Compressor (first in the chain)", "Bus Drums
// Parallel created". The Mix Assistant window keeps this list after Apply so
// the operator can find every strip that moved without opening each one.
//
// Built from the members the operator checked, read against the session as it
// was when Apply was pressed: the same decode-and-apply walk as step_diff, so
// the report cannot say something Apply did not send. No Qt, no engine.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "sonora/model/model.h"

namespace sonora::ui {

inline constexpr std::size_t kNoTrack = static_cast<std::size_t>(-1);

struct AppliedLine {
    std::string text;
    // The mixer index of the track this line is about, for "select"; kNoTrack
    // for a bus or the Master (no track row to select).
    std::size_t track = kNoTrack;
};

// `members` in apply order. A member that cannot be read against `before` is
// said in one last line instead of being dropped: a report that hides a change
// is the lie this window exists to avoid.
std::vector<AppliedLine> build_applied_report(const model::Snapshot& before,
                                              const std::vector<std::string>& members);

// One "- " line per entry, for the clipboard.
std::string applied_report_text(const std::vector<AppliedLine>& lines);

}  // namespace sonora::ui
