// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_rebuild/rebuild_model.h"

#include <algorithm>

#include "sonora/ui_guitar_rebuild/rebuild_verdict.h"

namespace sonora::ui_guitar_rebuild {

RebuildModel::RebuildModel(Config config) : config_(std::move(config)) {
    for (std::size_t i = 0; i < config_.buses.size(); ++i)
        if (!config_.preselected_bus.empty() && config_.buses[i].id == config_.preselected_bus)
            bus_ = static_cast<int>(i);
}

void RebuildModel::clear_result() {
    have_result_ = false;
    proposal_ = api::RebuildProposal{};
    stale_ = applied_ = undo_gone_ = false;
    apply_failure_.clear();
    end_ = End::None;
    message_.clear();
    step_ = 0;
}

void RebuildModel::load_reference(ui_tone_match::ReferenceInfo info) {
    if (running_) return;
    clear_result();
    ref_ = std::move(info);
    have_ref_ = true;
    confirmed_ = false;
    if (ref_.ok && ref_.length_s >= kRegionMinS) suggest_region();
}

void RebuildModel::suggest_region() {
    if (running_ || !ref_usable()) return;
    clear_result();
    const double len = std::min(kRegionSuggestS, ref_.length_s);
    start_ = ui_tone_match::suggest_region_start(ref_, len);
    end_s_ = start_ + len;
    confirmed_ = false;
}

void RebuildModel::use_region() {
    if (running_ || !ref_usable()) return;
    clear_result();
    confirmed_ = true;
}

void RebuildModel::drag_start(double s) {
    if (running_ || !ref_usable()) return;
    clear_result();
    // A handle stops at its limits and never pushes the other one.
    const double lo = std::max(0.0, end_s_ - kRegionMaxS), hi = end_s_ - kRegionMinS;
    start_ = std::clamp(s, lo, std::max(lo, hi));
    confirmed_ = true;
}

void RebuildModel::drag_end(double s) {
    if (running_ || !ref_usable()) return;
    clear_result();
    const double lo = start_ + kRegionMinS, hi = std::min(start_ + kRegionMaxS, ref_.length_s);
    end_s_ = std::clamp(s, lo, std::max(lo, hi));
    confirmed_ = true;
}

void RebuildModel::set_bus(int index) {
    if (running_ || index < -1 || index >= static_cast<int>(config_.buses.size()) || index == bus_) return;
    bus_ = index;
    clear_result();   // the analysis is of one bus
}

void RebuildModel::set_tolerance(double db) {
    if (running_ || !(db >= api::kMinRebuildToleranceDb && db <= api::kMaxRebuildToleranceDb) || db == tolerance_db_)
        return;
    tolerance_db_ = db;
    clear_result();   // the analysis was made against another tolerance
}

bool RebuildModel::region_silent() const {
    return confirmed_ && ui_tone_match::region_is_silent(ref_, start_, end_s_);
}

bool RebuildModel::can_analyse() const {
    return !running_ && analyser_ && ref_usable() && confirmed_ && !region_silent() && end_ != End::RegionSilent &&
           bus_ >= 0;
}

bool RebuildModel::make_request(RebuildRequest& out) const {
    if (!can_analyse()) return false;
    out.bus_id = config_.buses[static_cast<std::size_t>(bus_)].id;
    out.bus_name = config_.buses[static_cast<std::size_t>(bus_)].name;
    out.reference_path = ref_.path;
    out.region_start_s = start_;
    out.region_end_s = end_s_;
    out.tolerance_db = tolerance_db_;
    return true;
}

void RebuildModel::begin_run() {
    clear_result();
    running_ = true;
    step_ = 1;
    progress_ = RunProgress{};
}

void RebuildModel::on_progress(const RunProgress& p) {
    if (!running_) return;
    step_ = std::clamp(p.step, 1, 4);
    progress_ = p;
}

void RebuildModel::finish(const RunOutcome& o) {
    running_ = false;
    step_ = 0;
    message_ = o.message;
    using K = RunOutcome::Kind;
    switch (o.kind) {
    case K::Cancelled: end_ = End::Cancelled; return;   // nothing kept
    case K::Interrupted: end_ = End::Interrupted; return;
    case K::Failed: end_ = End::Failed; return;
    case K::ReferenceUnreadable: end_ = End::ReferenceUnreadable; return;
    case K::RegionSilent: end_ = End::RegionSilent; return;
    case K::Proposal: break;
    }
    api::RebuildProposal p;
    std::string why;
    if (!api::decode_rebuild_proposal(o.proposal_json, p, why)) {
        end_ = End::Invalid;
        message_ = why;
        return;
    }
    proposal_ = std::move(p);
    have_result_ = true;
    end_ = End::None;
    ++serial_;
}

bool RebuildModel::can_apply() const {
    return have_result_ && !stale_ && !applied_ && !recording_ && !nothing_to_apply() && !running_;
}

void RebuildModel::on_applied() {
    applied_ = true;
    undo_gone_ = false;
    apply_failure_.clear();
}

void RebuildModel::on_apply_failed(const std::string& message, bool stale, bool recording) {
    if (stale) {
        stale_ = true;   // the proposal was measured on a session that is gone
        return;
    }
    if (recording) recording_ = true;
    else apply_failure_ = message;
}

bool RebuildModel::request_undo(bool step_is_last) {
    if (!applied_) return false;
    if (!step_is_last) {
        undo_gone_ = true;
        return false;
    }
    return true;
}

void RebuildModel::on_undone() {
    applied_ = false;
    undo_gone_ = false;
}

}  // namespace sonora::ui_guitar_rebuild
