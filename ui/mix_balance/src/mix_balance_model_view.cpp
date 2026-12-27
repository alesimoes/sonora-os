// SPDX-License-Identifier: GPL-3.0-or-later
//
// MixBalanceModel::view(): the strings, enabled flags and rows of the spec's
// sections 2 to 4, computed from the model's state.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "sonora/analyze/mix_balance_search.h"
#include "sonora/ui_mix_balance/mix_balance_cells.h"
#include "sonora/ui_mix_balance/mix_balance_model.h"

namespace sonora::ui_mix_balance {

namespace {

std::string num(const char* f, double v) {
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

std::string clock_text(double s) {
    const int m = static_cast<int>(s / 60.0);
    return std::to_string(m) + ":" + num(s - m * 60.0 < 10.0 ? "0%.1f" : "%.1f", s - m * 60.0);
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

}  // namespace

int MixBalanceModel::not_within_count() const {
    if (!result_ || result_->kind != RunOutcome::Kind::Report) return 0;
    int n = 0;
    for (const auto& b :
         build_band_rows(result_->report, cfg_.target_table, cfg_.limits, cfg_.tolerances))
        n += b.tone == Tone::Close || b.tone == Tone::Beyond;
    for (const auto& m : build_metric_rows(result_->report, [this](const std::string& i) { return name_of(i); },
                                           cfg_.tolerances, cfg_.limits))
        n += m.tone == Tone::Close || m.tone == Tone::Beyond;
    return n;
}

std::string MixBalanceModel::status_for(State s) const {
    switch (s) {
    case State::Empty:
        return cfg_.tracks.empty() ? "No audio track feeds the mix bus. Route a track to the bus, or pick tracks."
                                   : "No track is picked. Pick at least one track to analyse.";
    case State::Ready: return "Ready. Analysis runs offline; no network.";
    case State::NoReference: return "Choose a reference file, or pick a genre.";
    case State::RefInvalid: return "This file cannot be read as audio.";
    case State::RefTooShort: return "The file is shorter than 5 s.";
    case State::NoRender:
        return "Rendering each track's pre-fader output offline is not available here: Analyse is off.";
    case State::Analysing:
        return rendering_ ? "Rendering the tracks offline. Nothing plays and nothing changes."
                          : "Searching. The best proposal so far is shown; it may change.";
    case State::Nothing: return "Nothing to do: the mix is already within tolerance. No insert is proposed.";
    case State::Balanced: return "Balanced: every band and metric within tolerance.";
    case State::Partly: {
        const int n = not_within_count();
        return "Partly balanced: " + std::to_string(n) + (n == 1 ? " item" : " items") +
               " beyond tolerance. Residuals show what the limits cannot reach.";
    }
    case State::LimitStop: return out_of_reach_text();
    case State::Budget:
        return "Stopped at budget: " + num("%.0f", analyze::kMixSearchBudgetSeconds) +
               " s. Best proposal so far; not converged.";
    case State::Cancelled: return "Search stopped. No proposal kept.";
    case State::Interrupted:
        return "Search interrupted: the analyzer stopped before it wrote a report. No proposal kept.";
    case State::Error: return "Analysis failed: " + (result_ ? result_->message : std::string());
    case State::Edited: return "Edited after the analysis: the residuals are from the search, not from your edit.";
    case State::LoudnessNotHeld: {
        const analyze::FeatureResidual* l = nullptr;
        for (const auto& r : proposal_.residuals)
            if (r.family == "loudness") l = &r;
        return "Loudness moved by " + num("%.1f", l ? l->distance : 0.0) + " LU and could not be held. Apply is off.";
    }
    case State::NotEnoughSlots: return slots_shortfall(proposal_, scope_, cfg_.strips);
    case State::Applied:
        // A fader is not an Edit > Undo step, and the operator is told so.
        if (accepted_levels().empty()) return "Applied as one undo step. Undo restores the inserts of the strips.";
        return scope_has_steps(proposal_, scope_)
                   ? "Applied. Undo restores the inserts of the strips; Put faders back restores the faders."
                   : "Applied: the faders moved. Put faders back restores them; Undo does not.";
    }
    return {};
}

Enabled MixBalanceModel::enabled_for(State s) const {
    Enabled e;
    const bool apply_like = s == State::Balanced || s == State::Partly || s == State::LimitStop ||
                            s == State::Budget || s == State::Edited;
    const bool inputs_ok = input_state() == State::Ready;
    const bool free_inputs = s != State::Analysing && s != State::Applied;
    e.scope = free_inputs && !cfg_.tracks.empty();
    e.target = free_inputs;
    e.choose_file = free_inputs;
    e.loudest = free_inputs && cfg_.loudest_start_s >= 0.0;
    e.analyse = free_inputs && inputs_ok;
    e.stop = s == State::Analysing;
    e.levels = apply_like || s == State::NotEnoughSlots;
    e.apply = apply_like && (scope_has_steps(proposal_, scope_) || !accepted_levels().empty());
    e.ab = apply_like && cfg_.preview_available;
    e.cancel = s != State::Applied && s != State::Analysing;
    e.open_insert_panel = e.close = s == State::Applied;
    return e;
}

std::string MixBalanceModel::reason_for(const std::string& strip, const std::string& title) const {
    const bool bus = is_bus_key(strip);
    const std::string who = lower(bus ? "bus" : name_of(strip));
    // The analyser heads a track's lines "Track <id>" (the planner finds the
    // strip by it); only a test's strip named that way matched before, so a
    // real track's card showed no reason.
    const std::string by_id = "track " + strip;
    for (const std::string& d : proposal_.diff) {
        const std::size_t colon = d.find(':');
        if (colon == std::string::npos) continue;
        std::string head = lower(d.substr(0, colon));
        if (bus && head == "mix bus") head = "bus";
        if ((head != who && (bus || head != by_id)) || lower(d).find(lower(title)) == std::string::npos) continue;
        const std::size_t dash = d.find(" - ");
        return dash == std::string::npos ? d.substr(colon + 1) : names_in(d.substr(dash + 3));
    }
    return {};
}

// "unmasks 806, 778" -> "unmasks Guit L, BaixoM": the analyser lists ids.
std::string MixBalanceModel::names_in(const std::string& reason) const {
    const std::string lead = "unmasks ";
    if (reason.compare(0, lead.size(), lead) != 0) return reason;
    std::string out = lead;
    std::size_t at = lead.size();
    while (at <= reason.size()) {
        std::size_t comma = reason.find(", ", at);
        if (comma == std::string::npos) comma = reason.size();
        out += (out.size() > lead.size() ? ", " : "") + name_of(reason.substr(at, comma - at));
        at = comma + 2;
    }
    return out;
}

void MixBalanceModel::fill_report(View& v) const {
    const analyze::MixBalanceReport& rep = result_->report;
    auto name = [this](const std::string& i) { return name_of(i); };
    v.has_report = true;
    v.band_head = "BUS BALANCE";
    v.bands = build_band_rows(rep, cfg_.target_table, cfg_.limits, cfg_.tolerances);
    v.metrics = build_metric_rows(rep, name, cfg_.tolerances, cfg_.limits);
    std::size_t total = 0;
    v.pairs = build_pair_rows(rep, name, leader(), pairs_all_ ? 0 : kPairsShown, total);
    v.pairs_more = total > v.pairs.size();
    v.pairs_title = "MASKING PAIRS  " + std::to_string(v.pairs.size()) + " of " + std::to_string(total) + " shown";
    v.limits = build_limit_chips(proposal_, cfg_.limits);
    v.proposal_title = proposal_.empty() ? "PROPOSAL  none" : "PROPOSAL";
}

void MixBalanceModel::fill_cards(View& v) const {
    std::vector<std::string> keys;
    if (!proposal_.bus.steps.empty()) keys.push_back("bus");
    for (const auto& t : cfg_.tracks)  // the mixer's order, not the report's
        for (const auto& pt : proposal_.tracks)
            if (pt.track_id == t.id && !pt.chain.steps.empty()) keys.push_back(t.id);
    const bool cannot_fit = state() == State::NotEnoughSlots;
    std::size_t at = 0;
    for (const std::string& k : keys) {
        const bool bus = is_bus_key(k);
        const analyze::ChainProposal& chain =
            bus ? proposal_.bus : std::find_if(proposal_.tracks.begin(), proposal_.tracks.end(),
                                               [&](const analyze::TrackChain& t) { return t.track_id == k; })->chain;
        CardView c;
        c.key = k;
        c.label = bus ? "Bus" : "Track";
        c.name = bus ? "Mix bus" : name_of(k);
        c.steps_text = std::to_string(chain.steps.size()) + (chain.steps.size() == 1 ? " step" : " steps");
        auto f = fold_override_.find(k);
        c.folded = f != fold_override_.end() ? f->second : at >= kCardsOpen;
        v.folded_more += at >= kCardsOpen && c.folded;
        StripSlots slots;
        const bool in_scope = scope_ == Scope::All || scope_ == (bus ? Scope::Bus : Scope::Tracks);
        c.caution = cannot_fit && in_scope && cfg_.strips && cfg_.strips(k, slots) && chain.steps.size() > slots.free.size();
        bool has_multiband = false;
        for (std::size_t i = 0; i < chain.steps.size(); ++i) {
            const analyze::ProposalStep& s = chain.steps[i];
            StepView sv;
            sv.index = static_cast<int>(i);
            sv.title = step_title(s.plugin_id);
            sv.reason = reason_for(k, sv.title);
            step_summary(s, sv.summary1, sv.summary2);
            const std::string prefix = cell_key(k, i, "");
            for (const auto& e : edited_) sv.edited = sv.edited || e.compare(0, prefix.size(), prefix) == 0;
            sv.sections = build_step_sections(s, k, i, bus, cfg_.limits);
            has_multiband = has_multiband || s.plugin_id == "multiband";
            c.steps.push_back(std::move(sv));
        }
        if (bus && !has_multiband) c.not_proposed = "Multiband not proposed: no measured gain above tolerance.";
        v.cards.push_back(std::move(c));
        ++at;
    }
}

View MixBalanceModel::view() const {
    View v;
    v.state = state();
    v.status = status_for(v.state);
    v.held = v.state == State::NoReference || v.state == State::RefInvalid || v.state == State::RefTooShort ||
             v.state == State::NoRender || v.state == State::Interrupted || v.state == State::Error ||
             v.state == State::LoudnessNotHeld || v.state == State::NotEnoughSlots;
    v.enabled = enabled_for(v.state);
    v.genre = genre_;
    v.reference_mode = reference_mode_;
    v.reference_name = have_ref_ ? ref_.name : std::string();
    const bool report = result_ && result_->kind == RunOutcome::Kind::Report && !running_;
    v.provisional_line = !reference_mode_ && !genre_.empty() && (report ? result_->report.target_provisional : cfg_.table_provisional);
    v.provisional_text = "Provisional curve: not measured yet. Results compare with a flat tilt.";
    v.nc_tag = cfg_.nc_table && !reference_mode_;
    if (report && genre_ == "auto" && !reference_mode_)
        v.resolved_note = "Auto: nearest is " + target_label(result_->report.target);

    v.tracks = rows_;
    v.scope_count = "Tracks " + std::to_string(selected_count()) + " of " + std::to_string(rows_.size()) + " selected";
    v.role_note = rows_.empty() ? std::string() : "Role model not installed, using rules.";
    v.region_start_s = region_start_;
    v.region_end_s = region_end_;
    v.region_text = "Region " + clock_text(region_start_) + " to " + clock_text(region_end_);

    v.show_progress = v.state == State::Analysing;
    if (v.show_progress)
        v.progress_text = rendering_ && render_total_ > 0
                              ? "Rendering track " + std::to_string(std::min(render_done_ + 1, render_total_)) + " of " +
                                    std::to_string(render_total_)
                          : rendering_ || !progress_.known ? "Rendering tracks"
                                                           : "Step " + std::to_string(progress_.step);

    if (report) {
        for (const auto& m : proposal_.levels) {
            std::string name;
            double fader_db = 0.0;
            if (fader_read(m.track_id, name, fader_db))
                v.levels.push_back(level_row(m, name, fader_db, left_.count(m.track_id) == 0));
        }
        fill_report(v);
        fill_cards(v);
    }
    v.apply_scope = scope_;
    v.ab_with = ab_with_;
    if (v.state == State::Nothing) v.ab_note = "No difference";
    else if (report && !cfg_.preview_available)
        v.ab_note = "A/B is off: no render path for the preview in this build. Apply is unaffected.";
    return v;
}

}  // namespace sonora::ui_mix_balance
