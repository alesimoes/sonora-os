// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Seat proposal as blocks with checkboxes (spec 2.5, ADR-0312 section 3):
// the vocal chain, the sends to new aux returns, the bed cuts and the bus
// ducking. A block maps to one ChainProposal step or one BedCut; its summary,
// its cells and its edits are computed here from the proposal itself, so the
// window shows exactly the values Apply would write. Ranges are the
// processors' own descriptors (spec 3.1); a value the table has no range for
// is applied as written and not drawn as a control.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/vocal_glue_proposal.h"
#include "sonora/ui_vocal_glue/vocal_glue_view.h"

namespace sonora::ui_vocal_glue {

enum class BlockGroup { Vocal, Sends, Cuts, Duck };

const char* block_group_id(BlockGroup g) noexcept;
const char* block_group_title(BlockGroup g) noexcept;

struct SeatBlock {
    std::string id;  // "eq", "aux.reverb", "cut.1", "bus.duck"
    BlockGroup group = BlockGroup::Vocal;
    int step = -1;  // index into proposal.chain.steps
    int cut = -1;   // index into proposal.bed_cuts
    bool checked = true;
    bool optional = false;  // starts unchecked (vocal_balance, the slap delay)
};

// Our plugin names ("EQ", "De-esser", ...); the id itself for an unknown one.
std::string plugin_display_name(const std::string& plugin_id);

// The blocks of a proposal in display order, with the spec's default checks:
// vocal chain checked except Vocal balance, the room send checked and the
// slap unchecked, the bed cuts checked, the bus ducking unchecked.
std::vector<SeatBlock> build_blocks(const analyze::VocalGlueProposal& p);

// "HPF 80 Hz   Bell 1 -2.0 dB   Air +1.5 dB", the values that matter.
std::string block_summary(const analyze::VocalGlueProposal& p, const SeatBlock& b);

// The parameter cells of a block, grouped (an eq's bells are sections).
std::vector<CellSection> block_sections(const analyze::VocalGlueProposal& p, const SeatBlock& b);

// Sets one value, clamped to its range; false when the block has no such
// editable parameter.
bool edit_block_param(analyze::VocalGlueProposal& p, const SeatBlock& b, const std::string& key, double value);

// The value as a cell shows it: "12.0 dB", "3000 Hz", "150 ms", "4.0:1".
std::string format_value(const CellParam& p, double value);

}  // namespace sonora::ui_vocal_glue
