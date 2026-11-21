// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mode chooser with its ceilings before the fit, the dry file, the
// request, and the progress of a fit: phases, step count, ETA, score cards.
#include "neural_test_support.h"

using namespace sonora::ui_tone_match;
using namespace sonora::ui_tone_match::test;

namespace {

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
    rc |= test_ready_says_fit_runs_offline();
    rc |= test_input_states_are_the_chain_flows();
    rc |= test_the_request_carries_the_modes_inputs();
    rc |= test_fitting_shows_phase_count_eta_and_only_cancel();
    rc |= test_paired_capture_shows_the_best_esr();
    rc |= test_eta_wording();
    rc |= test_ab_is_off_and_says_why_without_a_render_path();
    if (!rc) std::puts("ui_tone_match neural modes: ok");
    return rc;
}
