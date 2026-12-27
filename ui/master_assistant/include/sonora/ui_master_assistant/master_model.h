// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant window's state machine, without a window (spec
// section 4; ADR-0318). Inputs come in through plain calls (a mix file
// probed, a target picked, a run's progress and outcome, a chain value
// edited); view() returns what the window shows. Qt-free, so a test calls
// each transition and reads each state, string and enabled flag.
//
// Rules the model keeps for the operator:
// - A change to an input a result was made from (the file, the target, the
//   scope, the curve) drops the result: a chain for another target would be
//   a control that lies.
// - A cancelled run keeps nothing; an interrupted one says so.
// - Loudness never wins silently: the crest rows are always shown, with the
//   needed figure red when the target asks for more than the limit allows.
// - A/B is offered only with a loudness-matched preview render
//   (Config::ab_preview); without one the window says so and keeps it off.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "sonora/analyze/master_report.h"
#include "sonora/ui_master_assistant/master_runner.h"
#include "sonora/ui_master_assistant/master_view.h"
#include "sonora/ui_tone_match/reference_probe.h"
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_master {

// The descriptor of one chain parameter as the Insert panel's cell shows it
// (range, unit, taper, choices); false when the catalog has none, and then
// the value is written as proposed and not drawn as a control.
using CellDescriber =
    std::function<bool(const std::string& plugin_id, const std::string& param_id, ui_tone_match::CellParam& out)>;

struct Config {
    // A render path for a loudness-matched before/after preview exists.
    bool ab_preview = false;
    // The Mix Balance window exists in this build (spec Q5).
    bool mix_balance_available = false;
    CellDescriber describe;
};

constexpr double kReferenceMinSeconds = 10.0;

class MasterModel {
public:
    explicit MasterModel(Config config);

    const Config& config() const { return cfg_; }

    // --- the mix to analyse ---
    // A new file replaces the old one and drops the result.
    void set_source(ui_tone_match::ReferenceInfo info);
    void clear_source();

    // --- target, scope, curve ---
    void set_destination(analyze::MasterDestination d);
    // A figure edited by hand: the destination becomes custom. False, with
    // the refusal held, outside -30..-6 LUFS and -3..-0.1 dBTP.
    bool set_custom(double lufs, double ceiling_dbtp);
    void set_scope_region(bool region);
    void set_region(double start_s, double end_s);
    void set_curve_reference(bool reference);
    void set_reference(ui_tone_match::ReferenceInfo info);
    // What the chain may do to the bass. Until it is set: kept on the Sonora
    // curve, following the curve on a reference.
    void set_low_end(analyze::MasterLowEnd low_end);
    analyze::MasterLowEnd low_end() const;

    // --- running ---
    bool can_analyse() const;
    bool make_request(MasterRequest& out) const;
    void begin_run();
    void on_progress(const RunProgress& p);
    void finish(const RunOutcome& outcome);

    // --- the result ---
    bool has_result() const { return result_.has_value() && result_->kind == RunOutcome::Kind::Report; }
    // The report with the operator's edits: what Apply writes.
    const analyze::MasterReport& report() const { return report_; }
    // A value of step `step` changed after the proposal. False when the step
    // or parameter does not exist.
    bool edit_param(std::size_t step, const std::string& param_id, double value);
    std::vector<ui_tone_match::CellSection> sections(std::size_t step) const;
    void mark_applied();
    void set_ab_after(bool after);

    State state() const;
    View view() const;

private:
    State input_state() const;
    State result_state() const;
    bool chain_state(State s) const;
    void drop_result();
    bool source_silent() const;
    bool region_valid() const;
    Enabled enabled_for(State s) const;
    std::string status_for(State s) const;
    void fill_target(View& v) const;
    void fill_progress(View& v) const;
    void fill_result(View& v, State s) const;
    void fill_footer(View& v, State s) const;
    std::string first_fix_status() const;

    Config cfg_;
    ui_tone_match::ReferenceInfo src_;
    bool have_src_ = false;
    analyze::LoudnessTarget target_ = analyze::destination_target(analyze::MasterDestination::Sonora);
    bool scope_region_ = false;
    double region_start_ = 0.0, region_end_ = 0.0;
    bool curve_reference_ = false;
    ui_tone_match::ReferenceInfo ref_;
    bool have_ref_ = false;
    std::optional<analyze::MasterLowEnd> low_end_;
    std::string held_text_;  // a refused input, held until the next valid one

    bool running_ = false;
    RunProgress progress_;
    std::optional<RunOutcome> result_;
    analyze::MasterReport report_;  // editable copy of the result's
    std::vector<std::string> edited_;
    bool applied_ = false;
    bool ab_after_ = false;
};

}  // namespace sonora::ui_master
