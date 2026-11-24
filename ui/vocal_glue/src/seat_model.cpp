// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_vocal_glue/seat_model.h"

#include <algorithm>
#include <cstdio>

#include "sonora/ui_vocal_glue/seat_features_view.h"

namespace sonora::ui_vocal_glue {

namespace {

std::string fmt(const char* f, double v) {
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

constexpr const char* kAbNote =
    "Before / After needs an offline render of the proposal, which this build does not have. "
    "Apply it, listen, and Undo to compare.";

}  // namespace

const char* seat_state_name(SeatState s) noexcept {
    switch (s) {
    case SeatState::Empty: return "empty";
    case SeatState::Ready: return "ready";
    case SeatState::NoReference: return "no_reference";
    case SeatState::RateConverted: return "rate_converted";
    case SeatState::ReferenceInvalid: return "reference_invalid";
    case SeatState::ReferenceTooShort: return "reference_too_short";
    case SeatState::NoRegion: return "no_region";
    case SeatState::RegionSilent: return "region_silent";
    case SeatState::Analysing: return "analysing";
    case SeatState::Converged: return "converged";
    case SeatState::PartlyMatched: return "partly_matched";
    case SeatState::BudgetReached: return "budget_reached";
    case SeatState::Edited: return "edited";
    case SeatState::NotEnoughSlots: return "not_enough_slots";
    case SeatState::Cancelled: return "cancelled";
    case SeatState::Interrupted: return "interrupted";
    case SeatState::Error: return "error";
    case SeatState::Applied: return "applied";
    }
    return "empty";
}

SeatModel::SeatModel(SeatConfig config) : config_(std::move(config)) {}

// ---- reference ------------------------------------------------------------

void SeatModel::load_reference(ui_tone_match::ReferenceInfo info) {
    if (running_) return;
    ref_ = std::move(info);
    have_ref_ = true;
    region_confirmed_ = false;
    region_start_ = region_end_ = 0.0;
    have_report_ = false;
    end_ = End::None;
    applied_ = false;
    blocks_.clear();
    edited_.clear();
    if (ref_ok()) suggest_region();
}

void SeatModel::clear_reference() {
    if (running_) return;
    have_ref_ = false;
    region_confirmed_ = false;
    region_start_ = region_end_ = 0.0;
}

void SeatModel::suggest_region() {
    if (!ref_ok() || running_) return;
    const double len = std::min(kRefSuggestS, ref_.length_s);
    region_start_ = std::min(ui_tone_match::suggest_region_start(ref_, len), ref_.length_s - len);
    region_end_ = region_start_ + len;
    region_confirmed_ = false;
}

void SeatModel::use_region() {
    if (!ref_ok() || running_ || region_end_ <= region_start_) return;
    region_confirmed_ = true;
}

void SeatModel::drag_start(double s) {
    if (!ref_ok() || running_) return;
    region_start_ = std::clamp(s, std::max(0.0, region_end_ - kRefMaxS), region_end_ - kRefMinS);
    region_confirmed_ = true;
}

void SeatModel::drag_end(double e) {
    if (!ref_ok() || running_) return;
    region_end_ = std::clamp(e, region_start_ + kRefMinS, std::min(region_start_ + kRefMaxS, ref_.length_s));
    region_confirmed_ = true;
}

void SeatModel::set_isolation_on(bool on) {
    if (!running_) isolation_on_ = on;
}

// ---- analysis -------------------------------------------------------------

bool SeatModel::make_request(JobRequest& out, const std::string& session_path, const std::string& track_id) const {
    if (config_.lead_name.empty() || running_) return false;
    if (have_ref_ && (!ref_ok() || !region_confirmed_ ||
                      ui_tone_match::region_is_silent(ref_, region_start_, region_end_)))
        return false;
    JobRequest r;
    r.kind = JobRequest::Kind::Seat;
    r.session_path = session_path;
    r.track_id = track_id;
    if (have_ref_) {
        r.reference_path = ref_.path;
        r.region_start_s = region_start_;
        r.region_end_s = region_end_;
        r.isolate = isolation_on_;
    }
    out = std::move(r);
    return true;
}

void SeatModel::begin_run() {
    running_ = true;
    progress_ = {};
    end_ = End::None;
    have_report_ = false;
    applied_ = false;
    blocks_.clear();
    edited_.clear();
    proposal_ = {};
}

void SeatModel::on_progress(const JobProgress& p) {
    if (running_ && p.known) progress_ = p;
}

void SeatModel::finish(const JobOutcome& o) {
    if (!running_) return;
    running_ = false;
    using K = JobOutcome::Kind;
    if (o.kind == K::Done) {
        end_ = End::Report;
        have_report_ = true;
        report_ = o.seat;
        proposal_ = o.seat.proposal;
        blocks_ = build_blocks(proposal_);
        return;
    }
    end_ = o.kind == K::Cancelled ? End::Cancelled : o.kind == K::Interrupted ? End::Interrupted : End::Failed;
    failure_ = o.message;
}

// ---- proposal -------------------------------------------------------------

bool SeatModel::block_enabled(const SeatBlock& b) const {
    return b.group != BlockGroup::Duck && have_report_ && !running_ && !applied_;
}

bool SeatModel::set_checked(const std::string& id, bool checked) {
    for (auto& b : blocks_)
        if (b.id == id) {
            if (!block_enabled(b)) return false;
            b.checked = checked;
            return true;
        }
    return false;
}

bool SeatModel::edit_param(const std::string& id, const std::string& key, double value) {
    if (running_ || applied_) return false;
    for (const auto& b : blocks_)
        if (b.id == id) {
            if (!edit_block_param(proposal_, b, key, value)) return false;
            const std::string k = id + ":" + key;
            if (std::find(edited_.begin(), edited_.end(), k) == edited_.end()) edited_.push_back(k);
            return true;
        }
    return false;
}

std::vector<CellSection> SeatModel::sections(const std::string& id) const {
    for (const auto& b : blocks_)
        if (b.id == id) return block_sections(proposal_, b);
    return {};
}

analyze::VocalGlueProposal SeatModel::selected_proposal() const {
    analyze::VocalGlueProposal out;
    for (const auto& b : blocks_) {
        if (!b.checked || b.group == BlockGroup::Duck) continue;
        if (b.step >= 0) out.chain.steps.push_back(proposal_.chain.steps[static_cast<std::size_t>(b.step)]);
        if (b.cut >= 0) out.bed_cuts.push_back(proposal_.bed_cuts[static_cast<std::size_t>(b.cut)]);
    }
    return out;
}

int SeatModel::needed_slots() const {
    return static_cast<int>(std::count_if(blocks_.begin(), blocks_.end(), [](const SeatBlock& b) {
        return b.checked && b.group == BlockGroup::Vocal;
    }));
}

bool SeatModel::ducking_on() const { return false; }

// ---- state and view -------------------------------------------------------

SeatState SeatModel::state() const {
    if (config_.lead_name.empty()) return SeatState::Empty;
    if (running_) return SeatState::Analysing;
    if (applied_) return SeatState::Applied;
    if (end_ == End::Cancelled) return SeatState::Cancelled;
    if (end_ == End::Interrupted) return SeatState::Interrupted;
    if (end_ == End::Failed) return SeatState::Error;
    if (have_report_) {
        if (needed_slots() > config_.free_slots) return SeatState::NotEnoughSlots;
        if (!edited_.empty()) return SeatState::Edited;
        if (report_.stopped_at_budget) return SeatState::BudgetReached;
        const auto rows = build_feature_rows(report_.after, config_.tolerances, proposal_.chain.residuals, false);
        const bool all = std::all_of(rows.begin(), rows.end(), [](const FeatureRowView& r) { return !r.judged || r.tone == Tone::Within; });
        return all ? SeatState::Converged : SeatState::PartlyMatched;
    }
    if (have_ref_) {
        if (!ref_.ok) return SeatState::ReferenceInvalid;
        if (ref_.length_s < kRefMinS) return SeatState::ReferenceTooShort;
        if (!region_confirmed_) return SeatState::NoRegion;
        if (ui_tone_match::region_is_silent(ref_, region_start_, region_end_)) return SeatState::RegionSilent;
        return ref_.sample_rate != 48000.0 ? SeatState::RateConverted : SeatState::Ready;
    }
    return SeatState::NoReference;
}

std::string SeatModel::status(SeatState s) const {
    switch (s) {
    case SeatState::Empty: return "Select a vocal track to start.";
    case SeatState::Ready: return "Ready. Analysis is offline. Your vocal is not changed.";
    case SeatState::NoReference: return "No reference: the session's own bed is used.";
    case SeatState::RateConverted: return "Analysed at 48 kHz: the file is converted for the analysis.";
    case SeatState::ReferenceInvalid: return "This file cannot be read as audio.";
    case SeatState::ReferenceTooShort: return "The reference is shorter than 10 s.";
    case SeatState::NoRegion: return "Mark 10 to 30 s of the reference, then Use region.";
    case SeatState::RegionSilent: return "The region has no signal. Mark another region.";
    case SeatState::Analysing: return "Searching. The proposal appears when the search ends.";
    case SeatState::Converged: return "Matched: every judged feature within tolerance.";
    case SeatState::PartlyMatched: {
        const auto rows = build_feature_rows(report_.after, config_.tolerances, proposal_.chain.residuals, false);
        const auto n = std::count_if(rows.begin(), rows.end(), [](const FeatureRowView& r) { return r.judged && r.tone != Tone::Within; });
        return "Partly matched: " + std::to_string(n) + (n == 1 ? " feature" : " features") +
               " beyond tolerance. Residuals show what the chain cannot reach.";
    }
    case SeatState::BudgetReached:
        return "Stopped at budget: " + std::to_string(report_.evaluations) + " of " + std::to_string(report_.budget) +
               " evaluations. Best proposal found; not converged.";
    case SeatState::Edited:
        return "Edited after the analysis: the residuals are from the search, not from your edit.";
    case SeatState::NotEnoughSlots: {
        const int n = needed_slots();
        return "Needs " + std::to_string(n) + " free insert slot" + (n == 1 ? "" : "s") + " on " + config_.lead_name +
               "; it has " + std::to_string(config_.free_slots) + ".";
    }
    case SeatState::Cancelled: return "Analysis stopped. No proposal kept. Your session is unchanged.";
    case SeatState::Interrupted:
        return "Analysis interrupted: the analyzer stopped before it wrote a report. No proposal kept.";
    case SeatState::Error: return "Analysis failed: " + failure_;
    case SeatState::Applied: return "Applied as one undo step. Undo restores the session.";
    }
    return {};
}

SeatView SeatModel::view() const {
    SeatView v;
    const SeatState s = state();
    const bool lead = !config_.lead_name.empty();
    const bool idle = !running_;
    v.state = s;
    v.status = status(s);
    v.alarm = s == SeatState::ReferenceInvalid || s == SeatState::Error || s == SeatState::NotEnoughSlots ||
              s == SeatState::Interrupted;
    v.held = v.alarm || s == SeatState::ReferenceTooShort || s == SeatState::RegionSilent;
    v.lead_name = config_.lead_name;
    v.bed_text = std::to_string(config_.bed_tracks) + (config_.bed_tracks == 1 ? " track" : " tracks") +
                 ", summed as the mix plays now, offline";
    v.has_reference = have_ref_;
    v.reference_name = have_ref_ ? ref_.name : "none (optional)";
    v.isolation_on = isolation_on_;
    if (ref_ok()) {
        v.region_start_s = region_start_;
        v.region_end_s = region_end_;
        v.region_confirmed = region_confirmed_;
        v.region_suggested = !region_confirmed_;
        v.region_text = "Reference region " + fmt("%.1f", region_end_ - region_start_) + " s  (" + fmt("%.1f", region_start_) +
                        " to " + fmt("%.1f", region_end_) + " s)";
    } else {
        v.region_text = "Session region: chosen by the analyzer and shown after the analysis";
    }

    v.show_progress = running_;
    v.evaluation = progress_.evaluation;
    v.budget = progress_.budget;
    v.progress_text = progress_.known ? "Evaluations " + std::to_string(progress_.evaluation) + " / " +
                                            std::to_string(progress_.budget)
                                      : "Starting...";

    if (have_report_) {
        v.features = build_feature_rows(report_.after, config_.tolerances, proposal_.chain.residuals, ducking_on());
        for (const auto& r : v.features)
            if (r.judged) {
                ++v.judged_count;
                if (r.tone == Tone::Within) ++v.within_count;
            }
        for (int g = 0; g < 4; ++g) {
            const auto grp = static_cast<BlockGroup>(g);
            GroupView gv;
            gv.id = block_group_id(grp);
            gv.title = block_group_title(grp);
            int on = 0, all = 0;
            for (const auto& b : blocks_) {
                if (b.group != grp) continue;
                BlockView bv;
                bv.id = b.id;
                bv.name = b.cut >= 0 ? plugin_display_name("eq")
                                     : plugin_display_name(proposal_.chain.steps[static_cast<std::size_t>(b.step)].plugin_id);
                if (b.cut >= 0) {
                    const std::string& tid = proposal_.bed_cuts[static_cast<std::size_t>(b.cut)].track_id;
                    const auto it = config_.track_names.find(tid);
                    bv.target = it == config_.track_names.end() ? "track " + tid : it->second;
                    bv.name = bv.target;
                } else if (b.group == BlockGroup::Sends) {
                    bv.target = std::string("Glue ") + (proposal_.chain.steps[static_cast<std::size_t>(b.step)].plugin_id == "delay" ? "Slap" : "Room");
                    bv.name = bv.target + "  " + plugin_display_name(proposal_.chain.steps[static_cast<std::size_t>(b.step)].plugin_id);
                } else {
                    bv.target = config_.lead_name;
                }
                bv.summary = block_summary(proposal_, b);
                bv.checked = b.checked;
                bv.enabled = block_enabled(b);
                bv.optional = b.optional;
                bv.editable = !block_sections(proposal_, b).empty();
                bv.edited = std::any_of(edited_.begin(), edited_.end(), [&](const std::string& k) { return k.rfind(b.id + ":", 0) == 0; });
                if (b.group == BlockGroup::Duck) bv.note = "Applying bus ducking is not in this version: it needs a keyed bus.";
                gv.blocks.push_back(bv);
                if (b.group != BlockGroup::Duck) {
                    ++all;
                    on += b.checked ? 1 : 0;
                }
            }
            if (grp == BlockGroup::Duck) {
                const auto& after = report_.after.masking_loss_db;
                const double tol = config_.tolerances.masking_loss_max_db;
                gv.enabled = false;
                if (gv.blocks.empty())
                    gv.note = after.valid && after.value <= tol
                                  ? "Not needed: masking loss " + fmt("%.1f", after.value) + " dB is under " + fmt("%.0f", tol) + " dB."
                                  : "Not proposed by this analysis.";
                else
                    gv.note = "Proposed: masking loss " + fmt("%.1f", after.value) + " dB after the EQ. Applying it is not in this version.";
            } else if (gv.blocks.empty()) {
                continue;
            } else {
                gv.enabled = idle && !applied_;
                gv.checked = on == all && all > 0;
                gv.partial = on > 0 && on < all;
                v.checked_count += on;
                v.block_count += all;
            }
            v.groups.push_back(std::move(gv));
        }
        v.apply_label = "Apply " + std::to_string(v.checked_count);
    } else {
        v.apply_label = "Apply";
    }
    v.ab_note = kAbNote;

    SeatEnabled& e = v.enabled;
    const bool ref_blocking = have_ref_ && (s == SeatState::ReferenceInvalid || s == SeatState::ReferenceTooShort ||
                                            s == SeatState::NoRegion || s == SeatState::RegionSilent);
    e.choose_track = idle;
    e.analyse = lead && idle && !ref_blocking && !have_report_ && s != SeatState::Applied;
    // A finished analysis can be run again.
    if (lead && idle && !ref_blocking && (have_report_ || s == SeatState::Applied)) e.analyse = true;
    e.stop = !idle;
    e.choose_reference = lead && idle;
    e.isolation = lead && idle && have_ref_;
    e.suggest = ref_ok() && idle;
    e.use_region = ref_ok() && idle && !region_confirmed_;
    e.handles = ref_ok() && idle;
    e.edit = have_report_ && idle && !applied_;
    e.ab = false;
    e.apply = have_report_ && idle && !applied_ && s != SeatState::NotEnoughSlots && v.checked_count > 0;
    e.cancel = idle && s != SeatState::Applied;
    e.open_insert_panel = s == SeatState::Applied;
    e.close = idle && s == SeatState::Applied;
    return v;
}

}  // namespace sonora::ui_vocal_glue
