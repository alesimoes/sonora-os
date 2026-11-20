// SPDX-License-Identifier: GPL-3.0-or-later
//
// The proposed chain as cards and as parameter cells (spec 2.5, section 6).
// A card is a summary of one step; the full list of the selected step is a
// set of CellSection / CellParam that the window draws with the Insert
// panel's own cells (ADR-0304). Ranges, tapers and choices come from the
// instrument profile's searchable parameters, the processors' own
// descriptor ranges (ADR-0309 section 3); a value the profile has no range
// for is applied as written and not drawn as a control.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/instrument_profile.h"
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

// Whether a model in use carries a non-commercial licence in its manifest
// (ADR-0066). `kind` is "isolation" or "capture"; `id` the backend name or
// the capture id. Null: none does.
using NcProbe = std::function<bool(const std::string& kind, const std::string& id)>;

// Steps by position: "Pre EQ" (an eq before every other step), "Saturator",
// "Amp", "Cab", "Post EQ". Our names, no brand.
std::string step_role(const analyze::ChainProposal& p, std::size_t index);
std::string step_plugin_name(const std::string& plugin_id);

// One card per proposal step; when `captures_installed` is false and the
// proposal holds no amp, a ghost "No amp" card sits where the amp would be
// (it keeps the chain's shape visible). `edited` lists "step:param" keys
// changed after the match.
std::vector<CardView> build_cards(const analyze::ChainProposal& p, bool captures_installed,
                                  const std::vector<std::string>& edited, const NcProbe& nc);

// The parameter cells of step `index`, grouped (an eq's four bells are four
// sections, any other plugin one unnamed one).
std::vector<CellSection> build_sections(const analyze::ChainProposal& p, std::size_t index,
                                        const analyze::InstrumentProfile& profile);

// The value as the cell shows it: "12.0 dB", "3000 Hz", a choice label.
std::string format_param(const CellParam& p, double value);

// 0..1 along the control (log aware) and back, clamped; a choice snaps to a
// whole step.
double param_position(const CellParam& p, double value);
double param_value_at(const CellParam& p, double position);

std::string edit_key(std::size_t step, const std::string& param_id);

}  // namespace sonora::ui_tone_match
