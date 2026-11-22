// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant report as the window's rows and cards
// (docs/design/master-assistant-window.md sections 2.3 to 2.7). Pure
// functions of the report and the target: no state, so each row of the spec
// has a test that calls one and reads a string.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/master_report.h"
#include "sonora/ui_master_assistant/master_view.h"

namespace sonora::ui_master {

// printf into a std::string (the window's numbers are all one decimal).
std::string fmt(const char* format, ...);

Tone tone_of(analyze::Verdict v) noexcept;

// The crest-loss limit of the target (6 dB at -12 LUFS or louder, 4 below).
double crest_limit_db(const analyze::LoudnessTarget& t) noexcept;

// --- diagnosis (section 2.3 to 2.5) ---
std::vector<Tile> diagnosis_tiles(const analyze::MasterDiagnosis& d, const analyze::LoudnessTarget& t);
// `shown` are the bars; `before`, when set, the ghost ticks.
std::vector<BandBar> band_bars(const analyze::MasterDiagnosis& shown, const analyze::MasterDiagnosis* before);
std::string worst_band_text(const analyze::MasterDiagnosis& d);
std::vector<RowView> stereo_rows(const analyze::MasterDiagnosis& d);

// --- cost (section 2.6, 4.1) ---
// The loudness the chain falls short of its target by, in LU; 0 when within
// the tolerance or over.
double loudness_shortfall_lu(const analyze::MasterReport& r);
// What the target would need in crest, ESTIMATED as the loss achieved plus
// the loudness still missing: the report carries no such figure, so the row
// says "estimated" and the number is never presented as a measurement.
double crest_needed_estimate_db(const analyze::MasterReport& r);
// `report` null: every chain figure is "-". The service rows depend on the
// target only and are always there.
std::vector<RowView> cost_rows(const analyze::MasterReport* report, const analyze::LoudnessTarget& t);
std::string dynamic_line(const analyze::MasterReport& r);

// --- measures with their reasons (the residuals of the report) ---
std::vector<RowView> measure_rows(const analyze::MasterReport& r);
int count_tone(const std::vector<RowView>& rows, Tone t);

// --- chain (section 2.7) ---
// Always four cards in the chain's order; a step the proposal does not hold
// is a pruned "Not needed" card with its reason. `edited` holds "step:param".
std::vector<CardView> chain_cards(const analyze::ChainProposal& p, const std::vector<std::string>& edited,
                                  bool ghosted);
std::string edit_key(std::size_t step, const std::string& param_id);

// The reasons a master chain cannot fix this without harm, one sentence each
// without the final period ("250 Hz is 7.4 dB too much"); empty when the
// diagnosis needs none. A fix-in-the-mix report with none of these is the
// "already dense" case.
std::vector<std::string> fix_reasons(const analyze::MasterDiagnosis& before);

// "Sonora -12": the undo step's name is "Master Assistant: " + this.
std::string target_label(const analyze::LoudnessTarget& t);
std::string target_text(const analyze::LoudnessTarget& t);

}  // namespace sonora::ui_master
