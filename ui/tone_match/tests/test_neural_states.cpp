// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every state of spec section 8, by the exact status string, held flag and
// enabled controls: the fit's endings, the Tone tab, the plugin's statuses.
#include "neural_test_support.h"

using namespace sonora::ui_tone_match;
using namespace sonora::ui_tone_match::test;

namespace {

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
    // The trainer's own sentence about the missing weights becomes an action.
    f.message = "tonematch: cannot read the base library manifest /x/training/base_library/manifest.json: [Errno 2]";
    r.fit(f);
    v = r.nm->view();
    CHECK(v.state == NState::Failed && v.held);
    CHECK(v.status.find("base amp models") != std::string::npos && v.status.find("Errno") == std::string::npos);
    f.message = "tonematch-neural: the trainer 'tools/train.sh' is not installed here (set SONORA_TRAIN_SH)";
    r.fit(f);
    CHECK(r.nm->view().status.find("trainer is not installed") != std::string::npos);
    // And the step that installs it, not only that it is missing.
    CHECK(r.nm->view().status.find("tools/train.sh setup") != std::string::npos);
    CHECK(r.nm->view().status.find("SONORA_TRAIN_SH") != std::string::npos);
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

}  // namespace

int main() {
    int rc = 0;
    rc |= test_dry_missing();
    rc |= test_no_alignment();
    rc |= test_no_base_model();
    rc |= test_gpu_unavailable_asks_before_the_cpu();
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
    if (!rc) std::puts("ui_tone_match neural states: ok");
    return rc;
}
