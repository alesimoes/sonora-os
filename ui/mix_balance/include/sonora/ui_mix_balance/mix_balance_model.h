// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Balance window's state machine, without a window (spec section 4;
// ADR-0315). Inputs come in through plain calls (a track picked, a target
// chosen, a reference loaded, a run's progress and outcome, a value edited);
// view() returns what the window shows. Qt-free, so a test calls each
// transition and reads each state, string and enabled flag.
//
// Rules the model keeps for the operator:
// - A change to what a result was made from (scope, leader, target,
//   reference, region) drops the result: a proposal for other tracks would be
//   a control that lies.
// - A cancelled run keeps nothing; an interrupted one says so.
// - The window never says "balanced" for a residual a limit stopped.
// - A refusal is `held` until the state changes.
// - Each window session starts from a fresh model: nothing of a previous
//   session stays.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "sonora/ui_mix_balance/mix_balance_apply.h"
#include "sonora/ui_mix_balance/mix_balance_levels.h"
#include "sonora/ui_mix_balance/mix_balance_rows.h"
#include "sonora/ui_mix_balance/mix_balance_runner.h"
#include "sonora/ui_mix_balance/mix_balance_view.h"
#include "sonora/ui_tone_match/reference_probe.h"

namespace sonora::ui_mix_balance {

constexpr double kMinRegionSeconds = 5.0;
constexpr double kLoudestSeconds = 60.0;
constexpr std::size_t kPairsShown = 6;
constexpr std::size_t kCardsOpen = 8;

struct TrackInfo {
    std::string id;  // the session track's id as decimal text
    std::string name;
    // Where the track sits in the mix: its fader plus every bus fader on its
    // way to the Master. The renders are pre-fader, so without it the
    // analyser balanced a mix nobody hears (every strip at 0 dB).
    double gain_db = 0.0;
    // The track's own fader: what a proposed level moves from.
    double fader_db = 0.0;
    // The sub-bus it feeds, as decimal text; empty when it goes straight to
    // the Master. Two tracks on one sub-bus are never cut for each other.
    std::string bus;
};

struct Config {
    std::vector<TrackInfo> tracks;  // audio tracks heard on the mix bus, directly or through buses, in mixer order
    double session_length_s = 0.0;
    bool render_available = false;   // each track's pre-fader render can be had offline
    bool preview_available = false;   // an A/B render path exists
    double loudest_start_s = -1.0;    // the loudest 60 s of the session; < 0: not known
    StripLookup strips;               // free insert slots per strip, for Apply
    TargetLookup target_table;        // genre table levels, for the band rows
    bool table_provisional = true;
    bool nc_table = false;            // the table in use derives from a non-commercial set
    // The genre word a new window starts with; empty: none, a reference or a
    // genre has to be chosen before Analyse.
    std::string start_target = "auto";
    analyze::MixLimits limits;
    analyze::MixTolerances tolerances;
};

class MixBalanceModel {
public:
    explicit MixBalanceModel(Config config);

    const Config& config() const { return cfg_; }

    // --- scope ---
    void select_all(bool on);
    void set_selected(const std::string& id, bool on);
    // One leader or none; starring a track picks it, unpicking clears it.
    void toggle_leader(const std::string& id);
    std::string leader() const;

    // --- target ---
    // False for a word that is not a genre (the choices of spec 3 row 1).
    bool set_genre(const std::string& word);
    void set_reference_mode(bool on);
    void load_reference(ui_tone_match::ReferenceInfo info);
    void clear_reference();

    // --- region ---
    void whole_song();
    void loudest();
    // Held inside the session, 5 s minimum.
    void set_region(double start_s, double end_s);

    // --- running ---
    bool can_analyse() const;
    // The ids to render, and the request without files yet.
    bool make_request(MixRequest& out) const;
    // The faders as they are when a run starts: the operator may have moved
    // them since the window opened. Unknown ids are ignored.
    void update_gains(const std::vector<TrackInfo>& now);
    void begin_run();
    void on_rendered();
    // `done` of `total` tracks rendered (TrackRenderer::progress).
    void on_render_progress(int done, int total);
    void on_progress(const RunProgress& p);
    void finish(const RunOutcome& outcome);

    // --- the result ---
    bool has_result() const { return result_.has_value(); }
    const analyze::MixBalanceProposal& proposal() const { return proposal_; }
    // A value of a card's step changed after the analysis; held inside the limit.
    bool edit_param(const std::string& key, double value);
    // False when no move is proposed for the track, or it is applied already.
    bool accept_level(const std::string& id, bool accept);
    // The moves Apply makes: accepted ones, when the scope moves faders.
    std::vector<analyze::LevelMove> accepted_levels() const;
    bool fader_read(const std::string& id, std::string& name, double& fader_db) const;
    void set_folded(const std::string& card, bool folded);
    void set_pairs_all(bool all) { pairs_all_ = all; }
    void set_apply_scope(Scope s);
    void set_ab_with(bool with) { ab_with_ = with; }
    void mark_applied();
    // Changes whenever the proposal does (a new run, a scope change, an
    // edited value), so an engine answer that arrives later can tell whether
    // the proposal it applied is still the one on screen.
    std::uint64_t result_serial() const { return result_serial_; }
    std::string apply_target() const;  // the report's target word, for the undo label

    State state() const;
    View view() const;

private:
    State input_state() const;
    State result_state() const;
    void drop_result();
    int selected_count() const;
    int not_within_count() const;
    Enabled enabled_for(State s) const;
    std::string status_for(State s) const;
    std::string out_of_reach_text() const;
    std::string name_of(const std::string& id) const;
    double gain_of(const std::string& id) const;
    std::string bus_of(const std::string& id) const;
    std::string names_in(const std::string& reason) const;
    bool is_bus_key(const std::string& k) const { return k == "bus"; }
    analyze::ChainProposal* chain_of(const std::string& strip);
    void fill_report(View& v) const;
    void fill_cards(View& v) const;
    std::string reason_for(const std::string& strip, const std::string& title) const;

    Config cfg_;
    std::vector<ScopeRow> rows_;
    std::string genre_;
    bool reference_mode_ = false;
    ui_tone_match::ReferenceInfo ref_;
    bool have_ref_ = false;
    double region_start_ = 0.0, region_end_ = 0.0;

    bool running_ = false, rendering_ = false;
    RunProgress progress_;
    int render_done_ = 0, render_total_ = 0;
    std::optional<RunOutcome> result_;
    analyze::MixBalanceProposal proposal_;
    std::set<std::string> edited_;
    std::set<std::string> left_;  // tracks whose fader move the operator left out
    std::map<std::string, bool> fold_override_;
    bool pairs_all_ = false;
    Scope scope_ = Scope::All;
    bool ab_with_ = false;
    bool applied_ = false;
    std::uint64_t result_serial_ = 0;
};

}  // namespace sonora::ui_mix_balance
