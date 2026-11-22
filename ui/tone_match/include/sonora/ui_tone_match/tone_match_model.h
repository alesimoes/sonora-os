// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match window's state machine, without a window (spec section 4;
// ADR-0309). Inputs come in through plain calls (a reference loaded, a
// region dragged, a DI chosen, a run's progress and outcome, a chain value
// edited); view() returns what the window shows. Qt-free, so a test calls
// each transition and reads each state, string and enabled flag.
//
// Rules the model keeps for the operator:
// - A change to the inputs a result was made from (reference, region, DI,
//   isolation) drops the result: a proposal for another region would be a
//   control that lies.
// - A cancelled run keeps nothing; an interrupted one says so.
// - A refusal is `held` until the state changes.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "sonora/analyze/instrument_profile.h"
#include "sonora/analyze/tonematch_report.h"
#include "sonora/ui_tone_match/reference_probe.h"
#include "sonora/ui_tone_match/tone_match_chain.h"
#include "sonora/ui_tone_match/tone_match_runner.h"
#include "sonora/ui_tone_match/tone_match_view.h"

namespace sonora::ui_tone_match {

struct Config {
    std::string track_name = "Guitar";
    int free_slots = 0;                  // the track's empty insert slots
    bool ml_installed = false;           // the ML stem model is installed
    bool record_di_available = false;    // the window can record the DI itself
    bool preview_available = false;      // an A/B render path exists
    NcProbe nc;                          // manifest licence lookup (ADR-0066)
    analyze::InstrumentProfile profile = analyze::guitar_profile();
};

// Loudness of the two sides of the A/B, from the analyzer's normalisation.
struct PreviewLoudness {
    bool ok = false;
    double reference_lufs = 0.0;
    double mine_lufs = 0.0;
};

class ToneMatchModel {
public:
    explicit ToneMatchModel(Config config);

    const Config& config() const { return cfg_; }
    void set_free_slots(int n);
    void set_ml_installed(bool installed);

    // --- reference and region ---
    // A new file replaces the old one and clears region, progress and
    // proposal; the DI stays (it is a normal take).
    void load_reference(ReferenceInfo info);
    void clear_reference();
    void suggest_region();
    void use_region();
    // A handle stops at its limit (5 s minimum, 30 s maximum, the file's
    // edges) and never pushes the other; dragging confirms the region.
    void drag_start(double seconds);
    void drag_end(double seconds);

    // --- DI, class, isolation ---
    void set_di(const std::string& path, double length_s);
    void clear_di();
    // False for kick and snare: they are the drum window's (DrumModel).
    bool set_class(analyze::InstrumentClass c);
    void set_isolation_on(bool on);
    void set_backend_ml(bool ml);

    // What the neural fit (neural_model.h) reads of the same inputs, so the two
    // flows share one reference, region and DI. `region_ok` is false until a
    // usable reference has a confirmed region with signal in it.
    struct Inputs {
        bool region_ok = false;
        std::string reference_path;
        double region_start_s = 0.0, region_end_s = 0.0;
        std::string di_path;
        double di_length_s = 0.0;
        double sample_rate = 0.0;
    };
    Inputs inputs() const;
    bool running() const { return running_; }

    // --- running ---
    bool can_match() const;
    bool make_request(ToneMatchRequest& out) const;
    void begin_run();
    void on_progress(const RunProgress& p);
    void finish(const RunOutcome& outcome);

    // --- the result ---
    const analyze::ChainProposal& proposal() const { return proposal_; }
    bool has_result() const { return result_.has_value(); }
    // A value of step `step` changed after the match.
    bool edit_param(std::size_t step, const std::string& param_id, double value);
    void mark_applied();
    void set_ab_mine(bool mine);
    void set_preview(const PreviewLoudness& p);
    std::vector<CellSection> sections(std::size_t step) const;

    State state() const;
    View view() const;

private:
    State input_state() const;
    void drop_result();
    bool region_ready() const;
    bool backend_missing() const;
    Enabled enabled_for(State s) const;
    std::string status_for(State s, const View& v) const;
    std::string gain_text() const;

    Config cfg_;
    ReferenceInfo ref_;
    bool have_ref_ = false;
    double region_start_ = 0.0, region_end_ = 0.0;
    bool region_confirmed_ = false;
    std::string di_path_;
    double di_length_ = 0.0;
    analyze::InstrumentClass cls_ = analyze::InstrumentClass::Guitar;
    bool isolation_on_ = true;
    bool backend_ml_ = false;

    bool running_ = false;
    RunProgress progress_;
    std::optional<RunOutcome> result_;  // the last run's outcome
    analyze::ChainProposal proposal_;   // editable copy of the report's
    std::vector<std::string> edited_;
    bool applied_ = false;
    bool ab_mine_ = false;
    PreviewLoudness preview_;
};

}  // namespace sonora::ui_tone_match
