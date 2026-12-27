// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "sonora/analyze/mix_balance_target.h"
#include "sonora/ui_mix_balance/mix_balance_cells.h"

namespace sonora::ui_mix_balance {

namespace {

std::string num(const char* f, double v) {
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

const analyze::FeatureResidual* residual_of(const analyze::MixBalanceProposal& p, const char* family) {
    for (const auto& r : p.residuals)
        if (r.family == family) return &r;
    return nullptr;
}

bool all_green(const analyze::MixBalanceProposal& p) {
    for (const auto& r : p.residuals)
        if (r.verdict != analyze::Verdict::Green) return false;
    return true;
}

}  // namespace

MixBalanceModel::MixBalanceModel(Config config) : cfg_(std::move(config)) {
    for (const auto& t : cfg_.tracks) rows_.push_back({t.id, t.name, "Other", true, false});
    region_end_ = cfg_.session_length_s;
    genre_ = cfg_.start_target;
    reference_mode_ = genre_.empty();
}

// --- scope -----------------------------------------------------------------

void MixBalanceModel::drop_result() {
    result_.reset();
    proposal_ = {};
    edited_.clear();
    left_.clear();
    fold_override_.clear();
    applied_ = false;
    ab_with_ = false;
    pairs_all_ = false;
    ++result_serial_;
}

void MixBalanceModel::select_all(bool on) {
    if (running_) return;
    for (auto& r : rows_) {
        r.selected = on;
        if (!on) r.leader = false;
    }
    drop_result();
}

void MixBalanceModel::set_selected(const std::string& id, bool on) {
    if (running_) return;
    for (auto& r : rows_)
        if (r.id == id) {
            r.selected = on;
            if (!on) r.leader = false;
        }
    drop_result();
}

void MixBalanceModel::toggle_leader(const std::string& id) {
    if (running_) return;
    for (auto& r : rows_) {
        const bool was = r.leader;
        r.leader = r.id == id && !was;
        if (r.leader) r.selected = true;
    }
    drop_result();
}

std::string MixBalanceModel::leader() const {
    for (const auto& r : rows_)
        if (r.leader) return r.id;
    return {};
}

int MixBalanceModel::selected_count() const {
    int n = 0;
    for (const auto& r : rows_) n += r.selected;
    return n;
}

double MixBalanceModel::gain_of(const std::string& id) const {
    for (const auto& t : cfg_.tracks)
        if (t.id == id) return t.gain_db;
    return 0.0;
}

std::string MixBalanceModel::bus_of(const std::string& id) const {
    for (const auto& t : cfg_.tracks)
        if (t.id == id) return t.bus;
    return {};
}

std::string MixBalanceModel::name_of(const std::string& id) const {
    for (const auto& r : rows_)
        if (r.id == id) return r.name;
    return id;  // a track the session no longer has is named by its id, never guessed
}

// --- target and region -----------------------------------------------------

bool MixBalanceModel::set_genre(const std::string& word) {
    analyze::MixGenre g;
    if (running_ || !analyze::parse_mix_genre(word, g)) return false;
    genre_ = word;
    reference_mode_ = false;
    drop_result();
    return true;
}

void MixBalanceModel::set_reference_mode(bool on) {
    if (running_) return;
    reference_mode_ = on;
    drop_result();
}

void MixBalanceModel::load_reference(ui_tone_match::ReferenceInfo info) {
    if (running_) return;
    ref_ = std::move(info);
    have_ref_ = true;
    reference_mode_ = true;
    drop_result();
}

void MixBalanceModel::clear_reference() {
    if (running_) return;
    ref_ = {};
    have_ref_ = false;
    drop_result();
}

void MixBalanceModel::whole_song() {
    if (running_) return;
    region_start_ = 0.0;
    region_end_ = cfg_.session_length_s;
    drop_result();
}

void MixBalanceModel::loudest() {
    if (running_ || cfg_.loudest_start_s < 0.0) return;
    region_start_ = cfg_.loudest_start_s;
    region_end_ = std::min(cfg_.session_length_s, region_start_ + kLoudestSeconds);
    drop_result();
}

void MixBalanceModel::set_region(double start_s, double end_s) {
    if (running_) return;
    const double len = cfg_.session_length_s;
    start_s = std::max(0.0, std::min(start_s, len));
    end_s = std::max(0.0, std::min(end_s, len));
    if (end_s - start_s < kMinRegionSeconds) {
        // The handle that moved stops at the minimum; it never pushes the other.
        if (start_s + kMinRegionSeconds <= len) end_s = start_s + kMinRegionSeconds;
        else start_s = std::max(0.0, end_s - kMinRegionSeconds);
    }
    region_start_ = start_s;
    region_end_ = end_s;
    drop_result();
}

// --- running ---------------------------------------------------------------

State MixBalanceModel::input_state() const {
    if (cfg_.tracks.empty() || selected_count() == 0) return State::Empty;
    if (reference_mode_) {
        if (!have_ref_) return State::NoReference;
        if (!ref_.ok) return State::RefInvalid;
        if (ref_.length_s < kMinRegionSeconds) return State::RefTooShort;
    } else if (genre_.empty()) {
        return State::NoReference;
    }
    if (!cfg_.render_available) return State::NoRender;
    return State::Ready;
}

bool MixBalanceModel::can_analyse() const { return !running_ && input_state() == State::Ready; }

bool MixBalanceModel::make_request(MixRequest& out) const {
    if (!can_analyse()) return false;
    MixRequest r;
    for (const auto& t : rows_)
        if (t.selected) r.tracks.push_back({t.id, std::string(), t.name, "other", t.leader, gain_of(t.id), bus_of(t.id)});
    if (reference_mode_) r.reference_path = ref_.path;
    else r.target = genre_;
    r.have_region = region_start_ > 0.0 || region_end_ < cfg_.session_length_s;
    r.region_start_s = region_start_;
    r.region_end_s = region_end_;
    out = std::move(r);
    return true;
}

void MixBalanceModel::update_gains(const std::vector<TrackInfo>& now) {
    if (running_) return;
    for (auto& t : cfg_.tracks)
        for (const auto& n : now)
            if (n.id == t.id) {
                t.gain_db = n.gain_db;
                t.fader_db = n.fader_db;
            }
}

void MixBalanceModel::begin_run() {
    drop_result();
    running_ = true;
    rendering_ = true;
    progress_ = {};
    render_done_ = render_total_ = 0;
}

void MixBalanceModel::on_rendered() { rendering_ = false; }

void MixBalanceModel::on_render_progress(int done, int total) {
    if (!rendering_ || total <= 0) return;
    render_total_ = total;
    render_done_ = done < 0 ? 0 : (done > total ? total : done);
}

void MixBalanceModel::on_progress(const RunProgress& p) {
    if (running_ && p.known) {
        rendering_ = false;
        progress_ = p;
    }
}

void MixBalanceModel::finish(const RunOutcome& outcome) {
    running_ = false;
    rendering_ = false;
    result_ = outcome;
    proposal_ = {};
    edited_.clear();
    left_.clear();
    if (outcome.kind == RunOutcome::Kind::Report) proposal_ = outcome.report.proposal;
}

// --- edits -----------------------------------------------------------------

analyze::ChainProposal* MixBalanceModel::chain_of(const std::string& strip) {
    if (is_bus_key(strip)) return &proposal_.bus;
    for (auto& t : proposal_.tracks)
        if (t.track_id == strip) return &t.chain;
    return nullptr;
}

bool MixBalanceModel::edit_param(const std::string& key, double value) {
    if (!result_ || result_->kind != RunOutcome::Kind::Report || applied_) return false;
    std::string strip, id;
    std::size_t step = 0;
    if (!split_cell_key(key, strip, step, id)) return false;
    analyze::ChainProposal* c = chain_of(strip);
    if (!c || step >= c->steps.size()) return false;
    analyze::ProposalStep& s = c->steps[step];
    for (auto& p : s.params)
        if (p.id == id) {
            p.value = clamp_param(s.plugin_id, id, is_bus_key(strip), cfg_.limits, value);
            edited_.insert(cell_key(strip, step, id));
            ++result_serial_;
            return true;
        }
    return false;
}

bool MixBalanceModel::accept_level(const std::string& id, bool accept) {
    if (!result_ || applied_) return false;
    for (const auto& m : proposal_.levels)
        if (m.track_id == id) {
            if (accept ? left_.erase(id) > 0 : left_.insert(id).second) ++result_serial_;
            return true;
        }
    return false;
}

std::vector<analyze::LevelMove> MixBalanceModel::accepted_levels() const {
    std::vector<analyze::LevelMove> out;
    if (!scope_moves_faders(scope_)) return out;
    for (const auto& m : proposal_.levels)
        if (left_.count(m.track_id) == 0) out.push_back(m);
    return out;
}

bool MixBalanceModel::fader_read(const std::string& id, std::string& name, double& fader_db) const {
    for (const auto& t : cfg_.tracks)
        if (t.id == id) {
            name = t.name;
            fader_db = t.fader_db;
            return true;
        }
    return false;
}

void MixBalanceModel::set_folded(const std::string& card, bool folded) { fold_override_[card] = folded; }

void MixBalanceModel::set_apply_scope(Scope s) {
    if (s != scope_) ++result_serial_;
    scope_ = s;
}

void MixBalanceModel::mark_applied() { applied_ = true; }

std::string MixBalanceModel::apply_target() const {
    return result_ && result_->kind == RunOutcome::Kind::Report ? result_->report.target : genre_;
}

// --- the result's state ----------------------------------------------------

std::string MixBalanceModel::out_of_reach_text() const {
    if (!result_ || result_->kind != RunOutcome::Kind::Report) return {};
    const auto& rep = result_->report;
    if (!bus_eq_at_limit(proposal_, cfg_.limits)) return {};
    const std::string stop = "the bus EQ stops at " + num("%.0f", cfg_.limits.bus_eq_db) + " dB";
    BandMiss miss;
    if (worst_band_miss(rep, cfg_.target_table, cfg_.tolerances, miss))
        return "Out of reach: " + band_label(miss.band) + " needs " + num("%+.1f", -miss.needed) + " dB; " + stop +
               ". Residual " + num("%.1f", miss.residual) + " dB.";
    const analyze::FeatureResidual* bb = residual_of(proposal_, "band_balance");
    if (bb && bb->verdict != analyze::Verdict::Green)
        return "Out of reach: " + stop + ". Residual " + num("%.1f", bb->distance) + " dB.";
    return {};
}

State MixBalanceModel::result_state() const {
    const RunOutcome& o = *result_;
    switch (o.kind) {
    case RunOutcome::Kind::Cancelled: return State::Cancelled;
    case RunOutcome::Kind::Interrupted: return State::Interrupted;
    case RunOutcome::Kind::Failed: return State::Error;
    case RunOutcome::Kind::Report: break;
    }
    if (applied_) return State::Applied;
    const analyze::FeatureResidual* loud = residual_of(proposal_, "loudness");
    if (!proposal_.empty() && loud && loud->verdict != analyze::Verdict::Green) return State::LoudnessNotHeld;
    if (proposal_.empty() && all_green(proposal_)) return State::Nothing;
    if (cfg_.strips && !slots_shortfall(proposal_, scope_, cfg_.strips).empty()) return State::NotEnoughSlots;
    if (!edited_.empty() || !left_.empty()) return State::Edited;
    if (o.report.stopped_at_budget) return State::Budget;
    if (!proposal_.empty() && all_green(proposal_) && not_within_count() == 0) return State::Balanced;
    if (!out_of_reach_text().empty()) return State::LimitStop;
    return State::Partly;
}

State MixBalanceModel::state() const {
    if (running_) return State::Analysing;
    if (result_) return result_state();
    return input_state();
}

}  // namespace sonora::ui_mix_balance
