// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Seat tab's state machine (docs/design/vocal-glue-window.md 4.1,
// ADR-0312): an optional reference with its region, the analysis, nine
// feature rows judged by the analyzer's own verdicts, the proposal as
// checkable blocks, and Apply. It decides every status line and enabled
// flag; the window only draws it.
//
// What is not offered, and says so rather than looking live: A/B (no
// offline render path of the proposal exists in the window), and Apply of
// the bus ducking (it needs a keyed bus). The session's own region is the
// analyzer's to choose and is reported back; only the reference region is
// the operator's (the command takes --region for the reference only).
#pragma once

#include <map>
#include <string>
#include <vector>

#include "sonora/analyze/vocal_seat_features.h"
#include "sonora/ui_tone_match/reference_probe.h"
#include "sonora/ui_vocal_glue/seat_blocks.h"
#include "sonora/ui_vocal_glue/vocal_glue_job.h"
#include "sonora/ui_vocal_glue/vocal_glue_view.h"

namespace sonora::ui_vocal_glue {

constexpr double kRefMinS = 10.0;
constexpr double kRefMaxS = 30.0;
constexpr double kRefSuggestS = 20.0;

struct SeatConfig {
    std::string lead_name;  // empty: no vocal selected
    int bed_tracks = 0;
    int free_slots = 10;  // empty insert slots on the lead
    analyze::VocalSeatTolerances tolerances;
    std::map<std::string, std::string> track_names;  // bed cut track_id -> name
};

class SeatModel {
public:
    explicit SeatModel(SeatConfig config);

    // ---- reference ----
    void load_reference(ui_tone_match::ReferenceInfo info);
    void clear_reference();
    void suggest_region();
    void use_region();
    void drag_start(double s);
    void drag_end(double s);
    void set_isolation_on(bool on);

    // ---- analysis ----
    bool make_request(JobRequest& out, const std::string& session_path, const std::string& track_id) const;
    void begin_run();
    void on_progress(const JobProgress& p);
    void finish(const JobOutcome& o);

    // ---- proposal ----
    bool set_checked(const std::string& block_id, bool checked);
    bool edit_param(const std::string& block_id, const std::string& key, double value);
    std::vector<CellSection> sections(const std::string& block_id) const;
    // The proposal with only the checked, applicable blocks and the edited
    // values: exactly what Apply writes.
    analyze::VocalGlueProposal selected_proposal() const;
    const analyze::VocalGlueProposal& proposal() const { return proposal_; }
    const std::vector<SeatBlock>& blocks() const { return blocks_; }
    void set_free_slots(int n) { config_.free_slots = n; }
    // The session as it is now: the bed's size and the names its cuts show.
    void set_session(int bed_tracks, int free_slots, std::map<std::string, std::string> names) {
        config_.bed_tracks = bed_tracks;
        config_.free_slots = free_slots;
        config_.track_names = std::move(names);
    }
    void mark_applied() { applied_ = true; }

    bool running() const { return running_; }
    bool has_report() const { return have_report_; }
    const analyze::SeatReport& report() const { return report_; }
    SeatView view() const;

private:
    SeatState state() const;
    std::string status(SeatState s) const;
    bool ref_ok() const { return have_ref_ && ref_.ok && ref_.length_s >= kRefMinS; }
    bool block_enabled(const SeatBlock& b) const;
    int needed_slots() const;
    std::vector<FeatureRowView> feature_rows() const;
    bool ducking_on() const;

    SeatConfig config_;
    bool have_ref_ = false;
    ui_tone_match::ReferenceInfo ref_;
    double region_start_ = 0.0, region_end_ = 0.0;
    bool region_confirmed_ = false;
    bool isolation_on_ = false;

    bool running_ = false;
    JobProgress progress_;
    enum class End { None, Report, Cancelled, Interrupted, Failed } end_ = End::None;
    std::string failure_;
    bool have_report_ = false;
    analyze::SeatReport report_;
    analyze::VocalGlueProposal proposal_;
    std::vector<SeatBlock> blocks_;
    std::vector<std::string> edited_;  // "block:param"
    bool applied_ = false;
};

}  // namespace sonora::ui_vocal_glue
