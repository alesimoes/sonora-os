// SPDX-License-Identifier: GPL-3.0-or-later
//
// The text of the lossy-source warning shown beside the notes of a reference
// report whose source was graded as lossy (ADR-0350 section 5, amended by
// ADR-0362: the online download itself is gone, the grade policy stays).
#pragma once

#include <string_view>

namespace sonora::ui {

inline constexpr std::string_view kLossyBadge = "Lossy source (AAC/Opus)";
inline constexpr std::string_view kLossyWarning =
    "Reverb, dynamics and delay are at best Approximate, saturation is not "
    "measured, and the EQ above 16 kHz is ignored.";

}  // namespace sonora::ui
