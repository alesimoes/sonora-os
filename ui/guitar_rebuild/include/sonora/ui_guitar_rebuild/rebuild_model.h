// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Guitar Rebuild window's state machine (docs/design/guitar-rebuild.md
// section 4, ADR-0379): a reference with its region, the guitar bus, the
// analysis, the proposal as received, Apply and Undo. It decides every status
// line, enabled flag and verdict; the window only draws them. It does not
// recompute a value of the proposal: what the analyser measured is what is
// shown. Nothing here touches the engine; the controller sends Apply and tells
// the model how it went.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/api/guitar_rebuild.h"
#include "sonora/ui_guitar_rebuild/rebuild_runner.h"
#include "sonora/ui_guitar_rebuild/rebuild_text.h"
#include "sonora/ui_guitar_rebuild/rebuild_view.h"
#include "sonora/ui_tone_match/reference_probe.h"

namespace sonora::ui_guitar_rebuild {

inline constexpr double kRegionMinS = 5.0;
inline constexpr double kRegionMaxS = 30.0;
inline constexpr double kRegionSuggestS = 15.0;

struct Config {
    Lang lang = Lang::En;
    std::vector<BusChoice> buses;      // the session's buses
    std::string preselected_bus;       // the bus the window was opened from; may be empty
};

class RebuildModel {
public:
    explicit RebuildModel(Config config);

    // ---- reference and region (5.1, 5.2) ----
    void load_reference(ui_tone_match::ReferenceInfo info);
    void suggest_region();
    void use_region();
    void drag_start(double seconds);
    void drag_end(double seconds);

    // ---- source (5.3) ----
    void set_bus(int index);
    // The user's tolerance in dB, before Analyse (owner, 2026-12-15); refused
    // outside the contract's range, and a change clears the result.
    void set_tolerance(double db);
    double tolerance_db() const { return tolerance_db_; }
    void set_analyser_available(bool available) { analyser_ = available; }

    // ---- analysis (5.4) ----
    bool can_analyse() const;
    bool make_request(RebuildRequest& out) const;
    void begin_run();
    void on_progress(const RunProgress& p);
    void finish(const RunOutcome& o);
    bool running() const { return running_; }

    // ---- apply and undo (5.7) ----
    void set_recording(bool recording) { recording_ = recording; }
    bool can_apply() const;
    const api::RebuildProposal& proposal() const { return proposal_; }
    void on_applied();
    // `recording`: the engine refused because a take records; `stale`:
    // kMixPlanStale. Anything else is shown as its own reason.
    void on_apply_failed(const std::string& message, bool stale, bool recording);
    // True when Undo may be sent; false (and the state says why) when the Apply
    // step is no longer the last one in the history.
    bool request_undo(bool step_is_last);
    void on_undone();

    View view() const;
    State state() const;
    std::uint64_t result_serial() const { return serial_; }

private:
    enum class End { None, Cancelled, Interrupted, Failed, Invalid, ReferenceUnreadable, RegionSilent };

    void clear_result();
    bool ref_usable() const { return have_ref_ && ref_.ok && ref_.length_s >= kRegionMinS; }
    bool region_silent() const;
    std::string status(State s) const;
    void fill_result(View& v) const;
    bool nothing_to_apply() const {
        return proposal_.corrective_eq.empty() && proposal_.layers.empty() && !proposal_.render.rendered();
    }
    bool within_tolerance(std::string& why) const { return api::rebuild_within_tolerance(proposal_, why); }
    int beyond_count() const;

    Config config_;
    bool analyser_ = true;
    bool have_ref_ = false;
    ui_tone_match::ReferenceInfo ref_;
    double start_ = 0.0, end_s_ = 0.0;
    bool confirmed_ = false;
    int bus_ = -1;
    double tolerance_db_ = api::kDefaultRebuildToleranceDb;

    bool running_ = false;
    int step_ = 0;
    RunProgress progress_;
    End end_ = End::None;
    std::string message_;
    bool have_result_ = false;
    api::RebuildProposal proposal_;
    std::uint64_t serial_ = 0;

    bool recording_ = false, stale_ = false, applied_ = false, undo_gone_ = false;
    std::string apply_failure_;
};

}  // namespace sonora::ui_guitar_rebuild
