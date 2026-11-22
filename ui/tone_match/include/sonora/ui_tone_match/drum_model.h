// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum window's state machine, without a window (docs/design/
// tone-match-drum.md, ADR-0325/0326). Like the neural flow it reads the
// reference, region and source file the chain flow's ToneMatchModel already
// holds (the owner's kick or snare track takes the DI's place: drums are not
// re-played), adds the class, the mode choice and the run's outcome, and
// view() returns what the window shows. Qt-free.
//
// Rules the model keeps for the operator:
// - The class is the operator's: kick or snare, never guessed from a name.
// - A change to the inputs a result was made from drops it: a result for
//   another region or class would be a control that lies.
// - The body's tuning is a residual the chain cannot reach, never a red meter.
// - A refusal the operator must see is `held` until the state changes.
// - Only what the baseline engine does is offered: no Shape, Timbre, Voice,
//   Exact capture, A/B render or hit exclusion until their engines exist.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/ui_tone_match/drum_runner.h"
#include "sonora/ui_tone_match/drum_view.h"
#include "sonora/ui_tone_match/tone_match_model.h"

namespace sonora::ui_tone_match {

struct DrumConfig {
    analyze::InstrumentClass cls = analyze::InstrumentClass::Kick;
    int free_slots = 0;
};

class DrumModel {
public:
    DrumModel(const ToneMatchModel& base, DrumConfig config);

    void set_free_slots(int n) { cfg_.free_slots = n < 0 ? 0 : n; }
    analyze::InstrumentClass cls() const { return cfg_.cls; }
    // False for guitar (the chain flow's) and while a run is going.
    bool set_class(analyze::InstrumentClass c);
    void set_force_mix(bool on);
    void set_good_enough(bool on) { if (!running_) good_enough_ = on; }
    void set_best_budget(bool best) { if (!running_) best_budget_ = best; }

    // --- running ---
    bool can_match();
    bool make_request(DrumRequest& out);
    void begin_run();
    void on_progress(const DrumProgress& p);
    void finish(const DrumOutcome& o);
    bool running() const { return running_; }

    // --- the result ---
    bool has_result();
    const analyze::ChainProposal& proposal() const { return proposal_; }
    // A value of step `step` changed after the match; clamped to the plugin's range.
    bool edit_param(std::size_t step, const std::string& param_id, double value);
    std::vector<CellSection> sections(std::size_t step) const;
    void mark_applied();
    bool can_apply();

    DrumView view();

private:
    std::string inputs_key() const;
    void sync_inputs();
    void drop_result();
    bool report_ready() const { return outcome_ && outcome_->kind == DrumOutcome::Kind::Report; }
    DrumState state_now();
    DrumState input_state() const;
    DrumState result_state() const;
    std::vector<MeterView> meters_now() const;
    DrumEnabled enabled_for(DrumState s) const;
    std::string status_for(DrumState s, const View& base, const DrumView& v) const;
    void fill_result(DrumView& v) const;
    void fill_progress(DrumView& v) const;

    const ToneMatchModel& base_;
    DrumConfig cfg_;
    analyze::InstrumentProfile profile_;
    bool force_mix_ = false;
    bool good_enough_ = true;
    bool best_budget_ = false;
    std::string inputs_key_;

    bool running_ = false;
    DrumProgress progress_;
    std::optional<DrumOutcome> outcome_;
    analyze::ChainProposal proposal_;
    std::vector<std::string> edited_;
    bool applied_ = false;
};

}  // namespace sonora::ui_tone_match
