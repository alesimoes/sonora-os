// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every state of spec section 8, by the exact status string, held flag and
// enabled controls; the mode chooser with its ceilings before the fit; the
// progress, the score cards and the cancel rules. The fits are the fake
// runner's, so nothing here trains anything.
#include "sonora/ui_tone_match/neural_fakes.h"
#include "sonora/ui_tone_match/neural_model.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
using namespace sonora::ui_tone_match::test;
namespace analyze = sonora::analyze;
namespace tmc = sonora::tonematch;

namespace {

struct Rig {
    ToneMatchModel base{config()};
    NeuralConfig cfg;
    std::unique_ptr<NeuralModel> nm;
    Rig() {
        cfg.free_slots = 4;
        cfg.preview_available = false;
        nm = std::make_unique<NeuralModel>(base, cfg);
        nm->set_usable_base_models(2);
    }
    void ready() { make_ready(base); }
    // A full fit to the end with the given outcome.
    void fit(const NeuralOutcome& o, bool on_cpu = false) {
        nm->begin_run(on_cpu);
        NeuralProgress p;
        p.known = true;
        p.last.phase = analyze::FitPhase::Fitting;
        p.last.step = 1240;
        p.last.total_steps = 3000;
        p.last.eta_s = 360.0f;
        nm->on_progress(p);
        nm->finish(o);
    }
};

NeuralOutcome report_with(tmc::Mode mode, analyze::FitStop stop, analyze::Kept kept = analyze::Kept::Neural) {
    NeuralOutcome o = fake_report_outcome(mode);
    o.report.stop = stop;
    o.report.kept = kept;
    return o;
}

int test_modes_show_their_ceiling_before_the_fit() {
    Rig r;
    NeuralView v = r.nm->view();
    CHECK(v.modes.size() == 3);
    CHECK_EQ_STR(v.modes[0].title, "Paired capture");
    CHECK_EQ_STR(v.modes[0].subtitle, "Up to Exact capture");
    CHECK_EQ_STR(v.modes[1].subtitle, "Up to Matched");
    CHECK_EQ_STR(v.modes[2].subtitle, "Up to Approximate");
    CHECK_EQ_STR(v.modes[2].tooltip, "This is a mix. Up to Approximate.");
    CHECK(v.modes[1].selected && !v.modes[0].selected);
    CHECK_EQ_STR(v.expected_line, "Expected: up to Matched. Measured after the fit, not promised.");
    CHECK_EQ_STR(v.ceiling_sentence,
                 "Up to Matched. Matches the rig's sound and its level behaviour. Not your strings, hands or playing.");
    r.nm->set_mode(NeuralMode::Capture);
    v = r.nm->view();
    CHECK_EQ_STR(v.ceiling_sentence,
                 "Up to Exact capture. Matches the device chain between DI and microphone, sample by sample.");
    CHECK_EQ_STR(v.expected_line, "Expected: up to Exact capture. Measured after the fit, not promised.");
    r.nm->set_mode(NeuralMode::Mix);
    v = r.nm->view();
    CHECK_EQ_STR(v.ceiling_sentence,
                 "Up to Approximate. The mix bus, the room and the other instruments are not recoverable.");
    CHECK_EQ_STR(v.separation_line, "Separation is HPSS (local): Approximate at best.");
    return 0;
}

int test_the_detector_only_tags_a_segment() {
    Rig r;
    r.nm->set_detected(NeuralMode::Mix);
    NeuralView v = r.nm->view();
    CHECK(v.modes[2].detected && !v.modes[1].detected);
    CHECK(v.modes[1].selected);  // the tag is not a choice
    return 0;
}

int test_the_dry_zone_belongs_to_paired_capture() {
    Rig r;
    r.ready();
    NeuralView v = r.nm->view();
    CHECK(!v.show_dry && v.show_di);
    r.nm->set_dry("/takes/dry.wav", 20.0);  // a dropped dry file selects Paired capture
    v = r.nm->view();
    CHECK(v.mode == NeuralMode::Capture && v.show_dry && !v.show_di);
    CHECK_EQ_STR(v.dry_text, "dry.wav  (20.0 s)");
    r.nm->set_mode(NeuralMode::Isolated);
    CHECK(!r.nm->view().show_dry);
    return 0;
}

int test_dry_missing() {
    Rig r;
    r.ready();
    r.nm->set_mode(NeuralMode::Capture);
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::DryMissing && v.held);
    CHECK_EQ_STR(v.status, "Paired capture needs the dry of the same take. Add it, or choose Isolated stem.");
    CHECK(v.enabled.dry_zone && v.enabled.mode && v.enabled.cancel && !v.enabled.match);
    return 0;
}

int test_no_alignment() {
    Rig r;
    r.ready();
    r.nm->set_dry("/takes/dry.wav", 20.0);
    r.nm->set_alignment(true, 12.4);
    NeuralView v = r.nm->view();
    CHECK_EQ_STR(v.alignment_text, "Aligned: offset +12.4 ms");
    CHECK(v.state == NState::None && v.enabled.match);
    r.nm->set_alignment(false, 0.0);
    v = r.nm->view();
    CHECK(v.state == NState::NoAlignment && v.held && v.alignment_caution);
    CHECK_EQ_STR(v.status, "No alignment between the reference and the dry. Check that both are the same take.");
    CHECK(!v.enabled.match && v.enabled.dry_zone && v.enabled.cancel);
    return 0;
}

int test_no_base_model() {
    Rig r;
    r.nm->set_usable_base_models(0);
    r.ready();
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::NoBaseModel && v.held);
    CHECK_EQ_STR(v.status,
                 "No base model installed. Isolated stem and Mix need one; Paired capture needs one for its warm start.");
    CHECK(!v.enabled.match && v.enabled.native_only && v.enabled.mode && v.enabled.cancel);
    return 0;
}

int test_gpu_unavailable_asks_before_the_cpu() {
    Rig r;
    r.nm->set_gpu_available(false);
    r.ready();
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::GpuUnavailable && v.confirm_cpu);
    CHECK_EQ_STR(v.status, "No GPU found. Fitting runs on the CPU: Fast takes about 45 min.");
    CHECK(v.enabled.start_on_cpu && !v.enabled.match && v.enabled.cancel);
    CHECK(!v.enabled.best_budget);
    CHECK_EQ_STR(v.best_tooltip, "Best needs a GPU (about 30 min).");
    r.nm->set_budget(Budget::Best);  // refused: Best needs a GPU
    CHECK(r.nm->view().budget == Budget::Fast);
    return 0;
}

int test_ready_says_fit_runs_offline() {
    Rig r;
    r.ready();
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::None && v.enabled.match);
    CHECK_EQ_STR(v.status, "Ready. Fit runs offline; no network.");
    CHECK_EQ_STR(v.budget_text, "Fast: about 10 min on GPU, 45 min on CPU.");
    r.nm->set_budget(Budget::Best);
    CHECK_EQ_STR(r.nm->view().budget_text, "Best: about 30 min on GPU.");
    r.nm->set_mode(NeuralMode::Mix);
    CHECK_EQ_STR(r.nm->view().status, "Separation is HPSS (local): Approximate at best.");
    return 0;
}

// Before the inputs are there the chain flow's own guidance stands.
int test_input_states_are_the_chain_flows() {
    Rig r;
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::None && v.status.empty() && !v.enabled.match);
    CHECK(v.base_state == State::Empty);
    return 0;
}

int test_the_request_carries_the_modes_inputs() {
    Rig r;
    r.ready();
    NeuralRequest q;
    CHECK(!r.nm->make_request(q, ""));  // no session folder: nowhere to write the model
    CHECK(r.nm->make_request(q, "/sessions/one"));
    CHECK(q.reference_path == "/refs/my-reference-file.wav" && q.di_path == "/takes/Tone Match DI 3.wav");
    CHECK(q.dry_path.empty() && q.mode == NeuralMode::Isolated && q.good_enough && q.budget == Budget::Fast);
    r.nm->set_good_enough(false);
    r.nm->set_dry("/takes/dry.wav", 20.0);
    CHECK(r.nm->make_request(q, "/sessions/one"));
    CHECK(q.mode == NeuralMode::Capture && q.dry_path == "/takes/dry.wav" && q.di_path.empty() && !q.good_enough);
    return 0;
}

int test_fitting_shows_phase_count_eta_and_only_cancel() {
    Rig r;
    r.ready();
    r.nm->begin_run(false);
    NeuralProgress p;
    p.known = true;
    p.last.phase = analyze::FitPhase::Fitting;
    p.last.step = 1240;
    p.last.total_steps = 3000;
    p.last.eta_s = 360.0f;
    p.last.scores = {{kScoreBaseline, 2.31f}, {kScoreNeural, 1.87f}, {kScoreEsr, 0.0341f}};
    p.last.beats_baseline = true;
    r.nm->on_progress(p);
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::Fitting && v.show_progress);
    CHECK_EQ_STR(v.status, "Fitting. The best model so far is shown.");
    CHECK(v.phases.size() == 4);
    CHECK(v.phases[0].state == "done" && v.phases[1].state == "done");
    CHECK(v.phases[2].state == "current" && v.phases[3].state == "pending");
    CHECK_EQ_STR(v.phase_text, "Fitting to the reference");
    CHECK_EQ_STR(v.count_text, "Step 1240 / 3000");
    CHECK_EQ_STR(v.eta_text, "about 6 min left");
    CHECK_EQ_STR(v.baseline_card.title, "Native chain");
    CHECK_EQ_STR(v.baseline_card.score, "2.31");
    CHECK_EQ_STR(v.neural_card.score, "1.87");
    CHECK_EQ_STR(v.neural_card.note, "beats baseline");
    CHECK_EQ_STR(v.never_worse, "Never worse than the baseline: the lower score is kept.");
    CHECK(v.best_esr_text.empty());  // ESR is for Paired capture only
    CHECK(v.enabled.stop && !v.enabled.match && !v.enabled.mode && !v.enabled.budget && !v.enabled.good_enough);
    CHECK(!v.enabled.apply && !v.enabled.cancel);
    return 0;
}

int test_paired_capture_shows_the_best_esr() {
    Rig r;
    r.ready();
    r.nm->set_dry("/takes/dry.wav", 20.0);
    r.nm->begin_run(false);
    NeuralProgress p;
    p.known = true;
    p.last.phase = analyze::FitPhase::Baseline;
    p.last.step = 3;
    p.last.total_steps = 100;
    p.last.scores = {{kScoreEsr, 0.034f}};
    r.nm->on_progress(p);
    NeuralView v = r.nm->view();
    CHECK_EQ_STR(v.best_esr_text, "Best ESR so far 0.034");
    CHECK_EQ_STR(v.eta_text, "estimating");  // the baseline gives none
    CHECK_EQ_STR(v.neural_card.note, "Not yet better than the baseline");
    CHECK(v.neural_card.score.empty());  // unknown is never a zero
    return 0;
}

int test_eta_wording() {
    analyze::TrainerProgress p;
    p.total_steps = 100;
    p.step = 50;
    p.eta_s = 45.0f;
    CHECK_EQ_STR(eta_text(p), "under a minute left");
    p.eta_s = 0.0f;
    CHECK_EQ_STR(eta_text(p), "estimating");
    p.eta_s = 150.0f;
    CHECK_EQ_STR(eta_text(p), "about 3 min left");
    return 0;
}

int test_good_enough() {
    Rig r;
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::GoodEnough);
    o.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    r.fit(o);
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::GoodEnough && !v.held);
    CHECK_EQ_STR(v.status, "Stopped: good enough. Matched reached.");
    CHECK(v.show_result && v.badge.key == "matched" && v.kept_text == "Kept: neural model");
    CHECK(v.enabled.apply && v.enabled.ab == false && v.enabled.native_instead && v.enabled.cancel);
    return 0;
}

int test_budget_reached() {
    Rig r;
    r.ready();
    r.nm->set_budget(Budget::Best);
    r.fit(report_with(tmc::Mode::Isolated, analyze::FitStop::Budget));
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::BudgetReached);
    CHECK_EQ_STR(v.status,
                 "Stopped at budget: Best limit reached. Not converged. The best model is kept only if it beats the baseline.");
    return 0;
}

int test_not_reached_names_the_count_and_what_was_kept() {
    Rig r;
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Mix, analyze::FitStop::Done);
    o.report.tier = tmc::Tier::NotReached;
    o.report.features = {{"spectrum", "dB", 3.0f, 1.5f, false, "Separation residue: the guitar stem is not clean (bleed -14 dB)"},
                         {"fizz", "dB", 4.0f, 2.0f, false, ""}};
    r.fit(o);
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::NotReached);
    CHECK_EQ_STR(v.status, "Not reached: 2 features below Approximate. Kept: neural model.");
    CHECK_EQ_STR(v.badge.text, "NOT REACHED");
    CHECK_EQ_STR(v.features[0].reason, "Separation residue: the guitar stem is not clean (bleed -14 dB)");
    CHECK(v.enabled.apply && v.enabled.native_instead);
    return 0;
}

int test_kept_neural_and_kept_chain() {
    Rig r;
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::Done);
    o.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    r.fit(o);
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::KeptNeural);
    CHECK_EQ_STR(v.status, "Kept: neural model. It scores better than the native chain.");
    CHECK(v.enabled.save_preset && v.enabled.apply);

    Rig c;
    c.ready();
    NeuralOutcome k = report_with(tmc::Mode::Isolated, analyze::FitStop::Done, analyze::Kept::Chain);
    k.report.has_model = false;
    k.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    c.fit(k);
    v = c.nm->view();
    CHECK(v.state == NState::KeptChain);
    CHECK_EQ_STR(v.status, "Kept: native chain. The neural model did not beat it.");
    CHECK_EQ_STR(v.kept_text, "Kept: native chain");
    CHECK(!v.enabled.save_preset);  // no neural model to save
    CHECK(!v.enabled.apply && v.enabled.native_instead);  // the chain is applied by the chain flow
    return 0;
}

int test_cancel_keeps_nothing_and_keep_best_is_offered_only_when_it_beats_the_baseline() {
    Rig r;
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::Cancelled);
    o.kind = NeuralOutcome::Kind::Cancelled;
    o.report.baseline_score = 2.31f;
    o.report.neural_score = 1.87f;
    r.fit(o);
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::Cancelled && !v.held);
    CHECK_EQ_STR(v.status, "Fit cancelled. Nothing is written to the session.");
    CHECK(v.enabled.keep_best && v.enabled.match && v.enabled.cancel && !v.enabled.apply);
    CHECK(!r.nm->tone().present);  // nothing kept until Keep best is pressed
    CHECK(v.show_progress);        // frozen where it stopped

    Rig w;
    w.ready();
    NeuralOutcome worse = o;
    worse.report.neural_score = 2.5f;  // does not beat the baseline
    w.fit(worse);
    CHECK(!w.nm->view().enabled.keep_best);

    Rig n;
    n.ready();
    NeuralOutcome none;
    none.kind = NeuralOutcome::Kind::Cancelled;  // killed before any report
    n.fit(none);
    v = n.nm->view();
    CHECK(v.state == NState::Cancelled && !v.enabled.keep_best && v.enabled.match);
    return 0;
}

int test_interrupted_and_failed() {
    Rig r;
    r.ready();
    NeuralOutcome o;
    o.kind = NeuralOutcome::Kind::Interrupted;
    r.fit(o);
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::Interrupted && v.held);
    CHECK_EQ_STR(v.status, "Fit interrupted: the trainer stopped before it wrote a report. No model kept.");
    CHECK(v.enabled.match && !v.show_result);
    NeuralOutcome f;
    f.kind = NeuralOutcome::Kind::Failed;
    f.message = "the reference is silent";
    r.fit(f);
    v = r.nm->view();
    CHECK(v.state == NState::Failed && v.held);
    CHECK_EQ_STR(v.status, "Fit failed: the reference is silent");
    return 0;
}

int test_a_changed_input_drops_the_result() {
    Rig r;
    r.ready();
    r.fit(report_with(tmc::Mode::Isolated, analyze::FitStop::GoodEnough));
    CHECK(r.nm->view().show_result && r.nm->tone().present);
    r.base.drag_end(24.0);  // another region: the result was made for this one
    NeuralView v = r.nm->view();
    CHECK(!v.show_result && !r.nm->tone().present && !v.show_progress);
    // The same with the mode.
    r.fit(report_with(tmc::Mode::Isolated, analyze::FitStop::GoodEnough));
    CHECK(r.nm->view().show_result);
    r.nm->set_mode(NeuralMode::Mix);
    CHECK(!r.nm->view().show_result);
    return 0;
}

int test_tone_tab_starts_empty_and_edits_are_flagged() {
    Rig r;
    NeuralView v = r.nm->view();
    CHECK_EQ_STR(v.tone_status, "No model fitted yet: the plugin is bypassed and the signal passes through.");
    CHECK(!v.enabled.apply && !r.nm->edit_value("input_db", 3.0));
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::Done);
    o.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    r.fit(o);
    CHECK(r.nm->tone().present && r.nm->tone().from_fit);
    CHECK(r.nm->edit_value("input_db", 3.5));
    v = r.nm->view();
    CHECK(v.state == NState::EditedAfterFit && v.edited_dots);
    CHECK_EQ_STR(v.status, "Edited after the fit: the scores are from the fit, not from your edit.");
    CHECK(v.enabled.apply && v.enabled.cancel);
    CHECK(r.nm->edit_value("input_db", 0.0));  // back to the fit's value: not edited
    CHECK(r.nm->view().state == NState::KeptNeural);
    CHECK(!r.nm->edit_value("no_such_param", 1.0));
    CHECK(r.nm->edit_value("eq_low_db", 99.0));  // clamped, never refused silently
    CHECK(r.nm->values()[static_cast<std::size_t>(tmc::Param::EqLowDb)] == 12.0f);
    return 0;
}

int test_applied_and_saved_preset() {
    Rig r;
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::Done);
    o.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    r.fit(o);
    r.nm->set_tone_details("Lead crunch", true);
    NeuralView v = r.nm->view();
    CHECK(v.tone_name == "Lead crunch" && v.nc_tag);
    CHECK_EQ_STR(v.nc_tooltip,
                 "This model's licence is non-commercial. Check it before you use the result commercially.");
    r.nm->mark_saved_preset("Lead crunch");
    v = r.nm->view();
    CHECK(v.state == NState::SavedAsPreset);
    CHECK_EQ_STR(v.status, "Saved as preset \"Lead crunch\". The model is copied with its card.");
    r.nm->mark_applied();
    v = r.nm->view();
    CHECK(v.state == NState::Applied);
    CHECK_EQ_STR(v.status, "Applied as one undo step. Undo restores the plugin's model and controls.");
    CHECK(!v.enabled.apply);
    return 0;
}

int test_plugin_statuses() {
    Rig r;
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::Done);
    o.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    r.fit(o);
    r.nm->set_plugin_status(PluginStatus::ModelMissing);
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::ModelMissing && v.held);
    CHECK_EQ_STR(v.status,
                 "Model file missing from the session: plugin bypassed. Restore the session backup, or fit again. The take is not affected.");
    CHECK(v.plugin_warning == v.status && !v.enabled.apply);
    r.nm->set_plugin_status(PluginStatus::ModelDamaged);
    CHECK_EQ_STR(r.nm->view().status,
                 "Model file damaged (checksum does not match): plugin bypassed. The take is not affected.");
    r.nm->set_plugin_status(PluginStatus::NoVariantFits);
    v = r.nm->view();
    CHECK_EQ_STR(v.status,
                 "No model fits this machine's real-time budget: plugin bypassed. Use fewer instances or a smaller model.");
    CHECK(v.held && !v.enabled.apply);
    // Eco in use is information, not a warning: the plugin plays.
    r.nm->set_plugin_status(PluginStatus::EcoInUse);
    v = r.nm->view();
    CHECK(!v.held && v.plugin_warning.empty() && v.enabled.apply);
    CHECK_EQ_STR(v.plugin_info, "Full model too heavy for this machine: Eco is in use.");
    return 0;
}

int test_reloading_the_model() {
    Rig r;
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::Done);
    o.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    r.fit(o);
    r.nm->begin_reload();
    NeuralView v = r.nm->view();
    CHECK(v.state == NState::Reloading);
    CHECK_EQ_STR(v.status, "Reloading the model: a short gap in the sound.");
    r.nm->end_reload();
    CHECK(r.nm->view().state == NState::KeptNeural);
    return 0;
}

int test_a_tone_with_no_free_slot_says_so() {
    Rig r;
    r.nm->set_free_slots(0);
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::Done);
    o.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    r.fit(o);
    NeuralView v = r.nm->view();
    CHECK(v.held && !v.enabled.apply);
    CHECK_EQ_STR(v.status, "Needs 1 free insert slot; this track has 0.");
    return 0;
}

int test_ab_is_off_and_says_why_without_a_render_path() {
    Rig r;
    r.ready();
    NeuralOutcome o = report_with(tmc::Mode::Isolated, analyze::FitStop::Done);
    o.report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    r.fit(o);
    NeuralView v = r.nm->view();
    CHECK(!v.enabled.ab);
    CHECK_EQ_STR(v.ab_note, "A/B is not available in this build: the model cannot be rendered for listening yet.");
    r.nm->set_ab_source(2);
    CHECK(r.nm->view().ab_source == 1);  // refused: a switch that does nothing would lie

    Rig p;
    p.cfg.preview_available = true;
    p.nm = std::make_unique<NeuralModel>(p.base, p.cfg);
    p.nm->set_usable_base_models(1);
    p.ready();
    p.fit(o);
    p.nm->set_ab_source(2);
    v = p.nm->view();
    CHECK(v.enabled.ab && v.ab_source == 2 && v.ab_note.empty());
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_modes_show_their_ceiling_before_the_fit();
    rc |= test_the_detector_only_tags_a_segment();
    rc |= test_the_dry_zone_belongs_to_paired_capture();
    rc |= test_dry_missing();
    rc |= test_no_alignment();
    rc |= test_no_base_model();
    rc |= test_gpu_unavailable_asks_before_the_cpu();
    rc |= test_ready_says_fit_runs_offline();
    rc |= test_input_states_are_the_chain_flows();
    rc |= test_the_request_carries_the_modes_inputs();
    rc |= test_fitting_shows_phase_count_eta_and_only_cancel();
    rc |= test_paired_capture_shows_the_best_esr();
    rc |= test_eta_wording();
    rc |= test_good_enough();
    rc |= test_budget_reached();
    rc |= test_not_reached_names_the_count_and_what_was_kept();
    rc |= test_kept_neural_and_kept_chain();
    rc |= test_cancel_keeps_nothing_and_keep_best_is_offered_only_when_it_beats_the_baseline();
    rc |= test_interrupted_and_failed();
    rc |= test_a_changed_input_drops_the_result();
    rc |= test_tone_tab_starts_empty_and_edits_are_flagged();
    rc |= test_applied_and_saved_preset();
    rc |= test_plugin_statuses();
    rc |= test_reloading_the_model();
    rc |= test_a_tone_with_no_free_slot_says_so();
    rc |= test_ab_is_off_and_says_why_without_a_render_path();
    if (!rc) std::puts("ui_tone_match neural states: ok");
    return rc;
}
