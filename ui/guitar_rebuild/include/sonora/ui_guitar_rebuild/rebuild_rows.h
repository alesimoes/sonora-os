// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rows of a result (docs/design/guitar-rebuild.md sections 2.4 to 2.8):
// the six meters, the two index rows, the EQ list, the layer cards and the
// summary, each formatted from the proposal exactly as received.
#pragma once

#include <string>
#include <vector>

#include "sonora/api/guitar_rebuild.h"
#include "sonora/ui_guitar_rebuild/rebuild_text.h"
#include "sonora/ui_guitar_rebuild/rebuild_view.h"

namespace sonora::ui_guitar_rebuild {

struct ResultInput {
    const api::RebuildProposal& proposal;
    Lang lang;
};

std::vector<MeterRow> meter_rows(const ResultInput& in);
// Mud and harsh: the predicted index minus the reference's (ADR-0379 section 3).
IndexRow mud_row(const ResultInput& in);
IndexRow harsh_row(const ResultInput& in);
std::vector<std::string> eq_rows(const ResultInput& in);
std::vector<LayerCardView> layer_cards(const ResultInput& in);
void summary_line(const ResultInput& in, std::string& line, bool& loudness_over, bool& correlation_under);
// One line per region: "Low: now -2.1, target 0.0, after +0.3".
std::vector<std::string> curve_rows(const ResultInput& in);

inline constexpr std::size_t kMaxPlotPoints = 512;
// Reference, yours and the remaining difference (target - after) on the fine
// curve, thinned to at most kMaxPlotPoints for drawing.
std::vector<CurvePoint> curve_points(const ResultInput& in);

const char* verdict_word(Lang lang, Verdict v);

}  // namespace sonora::ui_guitar_rebuild
