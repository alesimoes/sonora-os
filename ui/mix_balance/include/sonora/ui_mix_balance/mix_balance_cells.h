// SPDX-License-Identifier: GPL-3.0-or-later
//
// The proposed `eq` and `multiband` steps as parameter cells (spec 2.9 and
// section 3): the Insert panel's own CellSection / CellParam, so the window
// draws them with InsertParamSection (ADR-0304). A cell's range is the
// plugin's descriptor range, narrowed to the proposal's hard limit where the
// limit is stricter (spec 3, rows 23, 27, 30): the card clamps at the limit
// and the insert panel keeps the full range. A parameter the table does not
// know is applied as written and not drawn as a control.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/mix_balance_proposal.h"
#include "sonora/ui_mix_balance/mix_balance_view.h"

namespace sonora::ui_mix_balance {

// The card's cell key: "<strip>#<step>:<parameter id>".
std::string cell_key(const std::string& strip, std::size_t step, const std::string& param_id);
bool split_cell_key(const std::string& key, std::string& strip, std::size_t& step, std::string& param_id);

// False for a parameter the window does not draw.
bool make_cell(const std::string& plugin_id, const std::string& param_id, bool bus, const analyze::MixLimits& lim,
               double value, CellParam& out);

// Grouped: an eq's bells ("Bell 1"), shelves, high-pass; a multiband's bands.
std::vector<CellSection> build_step_sections(const analyze::ProposalStep& s, const std::string& strip,
                                             std::size_t step, bool bus, const analyze::MixLimits& lim);

// The value held inside the cell's own range (the limit where it is stricter).
double clamp_param(const std::string& plugin_id, const std::string& param_id, bool bus,
                   const analyze::MixLimits& lim, double value);

// "EQ" / "Multiband"; one or two short readouts for the step's card.
std::string step_title(const std::string& plugin_id);
void step_summary(const analyze::ProposalStep& s, std::string& line1, std::string& line2);

}  // namespace sonora::ui_mix_balance
