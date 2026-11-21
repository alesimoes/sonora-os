// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum window's state machine, without a window
// (docs/design/tone-match-drum.md section 6 and 7; ADR-0325). Inputs come in
// through plain calls (a reference loaded, a region dragged, a class chosen,
// a hit excluded, a run's progress and outcome, a Shape value edited);
// view() returns what the window shows. Qt-free, so a test calls each
// transition and reads each state, string and enabled flag.
//
// Rules the model keeps for the operator:
// - A change to the inputs a result was made from (reference, region, source,
//   class, case, hits, isolation) drops the result: a proposal for another
//   region would be a control that lies.
// - A cancelled run writes and keeps nothing; an interrupted one says so.
// - A refusal is `held` until the state changes.
// - Voice is not a state of this window: its card is the reserved one.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "sonora/analyze/hit_features.h"
#include "sonora/ui_tone_match/drum_runner.h"
#include "sonora/ui_tone_match/drum_view.h"
#include "sonora/ui_tone_match/reference_region.h"
#include "sonora/ui_tone_match/tone_match_chain.h"

namespace sonora::ui_tone_match {

struct DrumConfig {
    std::string track_name = "Kick";
    int free_slots = 0;                 // the track's empty insert slots
    bool stem_installed = false;        // a drum stem model is installed (ADR-0066)
    std::string stem_name;              // its manifest display name, verbatim
    bool hits_available = false;        // a hit extractor is wired in
    bool hit_preview_available = false; // a reference hit can be played
    bool preview_available = false;     // the A/B render path exists
    std::string session_dir;            // where the analyzer writes the model
    NcProbe nc;                         // manifest licence lookup (ADR-0066)
};

// "kick" or "snare" from a track's name; `known` false when the name says
// neither, so the operator confirms (spec 7.4).
analyze::InstrumentClass class_from_track_name(const std::string& name, bool& known);

class DrumMatchModel {
public:
    explicit DrumMatchModel(DrumConfig config);

    const DrumConfig& config() const { return cfg_; }
    void set_free_slots(int n);

    // --- reference, region, source ---
    void load_reference(ReferenceInfo info);
    void suggest_region();
    void use_region();
    void drag_start(double seconds);
    void drag_end(double seconds);
    // The owner's audio: a file and the span of it the match reads.
    void set_source(const std::string& path, double start_s, double length_s);
    void clear_source();

    // --- class, case, print, isolation ---
    // The operator's choice; it confirms the class.
    void set_class(analyze::InstrumentClass c);
    void set_case(DrumCase c);          // Auto, Capture, Isolated, Mix
    void set_is_mix(bool mix);
    void set_print(const std::string& path, double length_s);
    void clear_print();
    void set_backend_stem(bool stem);

    // --- hits ---
    // True when a hit map should be (re)computed for the region and class.
    bool needs_hits() const;
    void set_hits(analyze::HitMap map);
    void toggle_hit(std::size_t chip_index);  // 0-based among the chips
    void set_hit_playing(int chip_index);     // -1: none
    bool hits_edited() const { return hits_edited_; }
    const analyze::HitMap& hit_map() const { return hits_; }

    // --- running ---
    bool can_match() const;
    bool make_request(DrumRequest& out) const;
    void begin_run();
    void on_progress(const DrumRunProgress& p);
    void finish(const DrumRunOutcome& outcome);
    void set_good_enough(bool on);

    // --- the result ---
    bool has_result() const;
    const tonematch_drum::PluginState& state_values() const { return plugin_; }
    const std::optional<analyze::ChainProposal>& native_chain() const { return native_; }
    // A Shape value changed after the match (clamped to the plugin's range).
    bool edit_param(const std::string& param_id, double value);
    void mark_applied();
    void set_ab(const std::string& choice);  // reference | mine | native
    void set_in_context(bool on);
    void set_preview_gain(bool ok, double gain_db);
    std::vector<CellSection> shape_cells(std::size_t card) const;

    DrumState state() const;
    DrumView view() const;

private:
    DrumState input_state() const;
    DrumState result_state() const;
    void drop_result();
    void drop_hits();
    bool report_result() const;
    bool backend_missing() const;
    bool isolation_active() const;
    DrumCase effective_case() const { return is_mix_ ? DrumCase::Mix : case_; }
    bool hits_current() const;
    DrumEnabled enabled_for(DrumState s) const;
    std::string status_for(DrumState s, const DrumView& v) const;
    void fill_reference(DrumView& v) const;
    void fill_mode(DrumView& v) const;
    void fill_isolation(DrumView& v) const;
    void fill_hits(DrumView& v) const;
    void fill_result(DrumView& v) const;
    void fill_progress(DrumView& v) const;

    DrumConfig cfg_;
    ReferenceRegion ref_;
    std::string source_path_;
    double source_start_ = 0.0, source_len_ = 0.0;
    analyze::InstrumentClass cls_ = analyze::InstrumentClass::Kick;
    bool class_confirmed_ = false;
    DrumCase case_ = DrumCase::Auto;
    bool is_mix_ = false;  // "This is a mix": forces M, disables S and C
    std::string print_path_;
    double print_len_ = 0.0;
    bool backend_stem_ = false;
    bool good_enough_ = true;

    analyze::HitMap hits_;
    bool have_hits_ = false;
    bool hits_edited_ = false;
    bool hits_changed_since_run_ = false;
    double hits_key_start_ = -1.0, hits_key_end_ = -1.0;
    analyze::InstrumentClass hits_key_cls_ = analyze::InstrumentClass::Kick;
    int hit_playing_ = -1;

    bool running_ = false;
    DrumRunProgress progress_;
    std::optional<DrumRunOutcome> result_;
    tonematch_drum::PluginState plugin_;  // editable copy of the fit's state
    std::optional<analyze::ChainProposal> native_;
    std::vector<std::string> edited_;
    bool applied_ = false;
    std::string ab_ = "reference";
    bool in_context_ = false;
    bool preview_ok_ = false;
    double preview_gain_db_ = 0.0;
    bool used_stem_ = false;  // the backend the last run asked for
};

}  // namespace sonora::ui_tone_match
