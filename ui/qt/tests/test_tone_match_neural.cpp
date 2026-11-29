// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_ui_tone_match_neural: a fit from a reference to Apply as one undo step; Cancel that leaves the session
// as it was; Keep best so far; the refusals; the Tone tab's staged edits.
#include "tone_match_neural_rig.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::tm_neural_test;

namespace {

void a_fit_walks_from_files_to_apply_as_one_undo_step() {
    Rig r;
    r.get_ready();
    CHECK(r.nstate() == "none");
    CHECK(r.nview().value("status").toString() == "Ready. Fit runs offline; no network.");
    CHECK(r.c->statusLine() == "Ready. Fit runs offline; no network.");  // the one line of the Match tab
    CHECK(r.nen("match"));
    r.nc()->match();
    CHECK(r.nstate() == "fitting" && r.nc()->running());
    CHECK(!r.nen("match") && r.nen("stop"));
    // The inputs are fixed while a fit runs.
    r.c->dragEnd(5.5);
    CHECK(r.c->view().value("regionEnd").toDouble() > 6.0);
    CHECK(r.run_to_end());
    CHECK(*r.runs == 1);
    CHECK(r.nstate() == "good_enough");
    CHECK(r.nview().value("badge").toMap().value("key").toString() == "matched");
    CHECK(r.nview().value("toneName").toString() == "Lead crunch");  // from the card, never the sha
    CHECK(r.nview().value("features").toList().size() == 1);
    CHECK(r.inserts_on_track() == 0);  // a fit writes nothing to the strip

    // The engine's side of plugin.file.set, scripted.
    struct Sent {
        uint64_t insert;
        std::string slot, path;
    };
    std::vector<Sent> sent;
    tmn::ModelSlotApply::Link link;
    link.available = [] { return true; };
    link.send = [&sent](uint64_t insert, const std::string& slot, const std::string& path) {
        sent.push_back({insert, slot, path});
        return uint64_t(77);
    };
    r.nc()->setFileLink(std::move(link));

    r.nc()->apply();
    CHECK(r.nstate() == "applied");
    CHECK(r.inserts_on_track() == 1);
    const auto ins = r.doc.snapshot().edit->tracks[0]->inserts[0];
    CHECK(ins.plugin.id == "urn:sonora:native:tonematch");
    // No state document rides in the insert: a hosted plugin restores only
    // its own format's state. The model follows as the "model" file slot.
    const model::InsertMix* applied_mix = r.doc.snapshot().mix.find_insert(ins.id);
    CHECK(applied_mix == nullptr || !applied_mix->state.has_value());
    CHECK(!fs::exists(r.session / "Plugin State"));
    CHECK(r.nc()->modelSlotState() == tmn::ModelSlotApply::State::Waiting);
    r.nc()->pollNow();
    CHECK(sent.empty());  // the chain is still starting: nothing is asked of the engine yet
    // The engine publishes the insert running: the model is sent, once.
    EngineFrame frame;
    frame.tracks.resize(2);
    frame.tracks[0].inserts[static_cast<std::size_t>(r.nc()->appliedSlot())].flags =
        kSlotPresent | kSlotActive | kSlotRunning;
    r.inserts.set_frame(frame, true);
    r.nc()->pollNow();
    r.nc()->pollNow();
    CHECK(sent.size() == 1);
    if (sent.size() != 1) return;
    CHECK(sent[0].insert == ins.id && sent[0].slot == "model");
    CHECK(sent[0].path == (r.session / "assets" / "tonematch" / (r.model_sha + ".nam")).string());
    CHECK(!r.nc()->onFileReply(5, true, ""));  // the trim panel's reply is not this one
    CHECK(r.nc()->onFileReply(77, true, "{}"));
    CHECK(r.nc()->modelSlotState() == tmn::ModelSlotApply::State::Loaded && r.nc()->notice().isEmpty());
    std::string why;
    CHECK(r.doc.undo(why));
    CHECK(r.inserts_on_track() == 0);  // one Undo, the whole apply
}

// The plugin refuses the model (over class E here, the file gone): the
// insert stays, and the reason is held with what to do, not a status line.
void a_refused_model_is_a_held_notice() {
    Rig r;
    r.get_ready();
    r.nc()->match();
    CHECK(r.run_to_end());
    tmn::ModelSlotApply::Link link;
    link.available = [] { return true; };
    link.send = [](uint64_t, const std::string&, const std::string&) { return uint64_t(9); };
    r.nc()->setFileLink(std::move(link));
    r.nc()->apply();
    EngineFrame frame;
    frame.tracks.resize(2);
    frame.tracks[0].inserts[static_cast<std::size_t>(r.nc()->appliedSlot())].flags =
        kSlotPresent | kSlotActive | kSlotRunning;
    r.inserts.set_frame(frame, true);
    r.nc()->pollNow();
    CHECK(r.nc()->onFileReply(9, false, "model not loaded: it is over the class E budget on this machine"));
    CHECK(r.nc()->modelSlotState() == tmn::ModelSlotApply::State::Failed);
    CHECK(r.nc()->notice().startsWith("The model was not loaded into Tone Match: model not loaded: it is over"));
    CHECK(r.nc()->notice().contains("passes the input"));
    CHECK(r.inserts_on_track() == 1);  // the insert and its values stay; Undo is the operator's
}

// An engine that does not offer plugin.files: said at once, held.
void an_engine_without_plugin_files_is_said_on_apply() {
    Rig r;
    r.get_ready();
    r.nc()->match();
    CHECK(r.run_to_end());
    tmn::ModelSlotApply::Link link;
    link.available = [] { return false; };
    link.send = [](uint64_t, const std::string&, const std::string&) { return uint64_t(1); };
    r.nc()->setFileLink(std::move(link));
    r.nc()->apply();
    CHECK(r.nc()->modelSlotState() == tmn::ModelSlotApply::State::Failed);
    CHECK(r.nc()->notice().contains("plugin.files is not offered"));
}

void cancel_leaves_the_session_untouched_and_keep_best_writes_on_press() {
    Rig r;
    r.get_ready();
    r.outcome->kind = tmn::NeuralOutcome::Kind::Cancelled;
    r.outcome->report.stop = analyze::FitStop::Cancelled;
    r.outcome->report.baseline_score = 2.31f;
    r.outcome->report.neural_score = 1.87f;
    r.nc()->match();
    r.nc()->stop();
    CHECK(r.run_to_end());
    CHECK(r.nstate() == "cancelled");
    CHECK(r.nview().value("status").toString() == "Fit cancelled. Nothing is written to the session.");
    CHECK(r.inserts_on_track() == 0);
    CHECK(!fs::exists(r.state_file_dir()));  // nothing written by Cancel
    CHECK(r.nen("keepBest") && r.nen("match"));
    r.nc()->keepBest();
    CHECK(r.inserts_on_track() == 1);
    CHECK(r.nstate() == "applied");
    std::string why;
    CHECK(r.doc.undo(why) && r.inserts_on_track() == 0);
}

void a_cancel_that_did_not_beat_the_baseline_offers_nothing() {
    Rig r;
    r.get_ready();
    r.outcome->kind = tmn::NeuralOutcome::Kind::Cancelled;
    r.outcome->report.stop = analyze::FitStop::Cancelled;
    r.outcome->report.baseline_score = 1.0f;
    r.outcome->report.neural_score = 1.5f;
    r.nc()->match();
    r.run_to_end();
    CHECK(r.nstate() == "cancelled" && !r.nen("keepBest"));
    r.nc()->keepBest();
    CHECK(r.inserts_on_track() == 0);
}

void the_refusals_leave_the_strip_as_it_was() {
    {  // no session folder: nowhere to write the model
        Rig r;
        r.get_ready();
        r.nc()->setSessionFolderSource([] { return std::string(); });
        r.nc()->match();
        CHECK(!r.nc()->running() && *r.runs == 0);
        CHECK(r.nc()->notice().contains("no session folder") || r.nc()->notice().contains("session folder"));
    }
    {  // the plugin is not installed: nothing half applied, no state file
        Rig r(false);
        r.get_ready();
        r.nc()->match();
        r.run_to_end();
        CHECK(r.nstate() == "good_enough");
        r.nc()->apply();
        CHECK(r.inserts_on_track() == 0);
        CHECK(r.nc()->notice().contains("not installed"));
        CHECK(r.nstate() != "applied");
        CHECK(!fs::exists(r.state_file_dir()));
    }
    {  // the trainer fails: said, nothing kept
        Rig r;
        r.get_ready();
        r.outcome->kind = tmn::NeuralOutcome::Kind::Failed;
        r.outcome->has_report = false;
        r.outcome->message = "the reference is silent";
        r.nc()->match();
        r.run_to_end();
        CHECK(r.nstate() == "failed");
        CHECK(r.nview().value("status").toString() == "Fit failed: the reference is silent");
        CHECK(!r.nview().value("showResult").toBool());
    }
    {  // no base model: Match is off, the chain search stays
        Rig r(true, false);
        r.get_ready();
        CHECK(r.nstate() == "no_base_model" && !r.nen("match") && r.nen("nativeOnly"));
        r.nc()->match();
        CHECK(*r.runs == 0);
    }
}

void gpu_unavailable_asks_before_the_cpu() {
    Rig r;
    r.nc()->setGpuAvailable(false);
    r.get_ready();
    CHECK(r.nstate() == "gpu_unavailable");
    CHECK(r.nview().value("confirmCpu").toBool());
    r.nc()->match();
    CHECK(*r.runs == 0);  // Match does not start a CPU fit by itself
    r.nc()->startOnCpu();
    CHECK(r.nc()->running() && *r.runs == 1);
    r.run_to_end();
}

void a_dry_file_selects_paired_capture_and_the_request_carries_it() {
    Rig r;
    r.get_ready();
    r.nc()->chooseDry(QStringLiteral("/no/such/dry.wav"));
    CHECK(!r.nc()->notice().isEmpty());  // held
    CHECK(r.nview().value("mode").toString() == "isolated");
    r.nc()->chooseDry(QString::fromStdString(write_wav(r.root, "dry.wav", 6.0)));
    CHECK(r.nview().value("mode").toString() == "capture" && r.nview().value("showDry").toBool());
    CHECK(r.nview().value("expectedLine").toString() ==
          "Expected: up to Exact capture. Measured after the fit, not promised.");
}

void the_tone_tab_edits_are_staged_until_apply() {
    Rig r;
    r.get_ready();
    r.nc()->match();
    r.run_to_end();
    CHECK(r.nc()->sections().size() == 4);
    CHECK(r.nc()->panelValues().value("gate_threshold_db").toMap().value("text").toString() == "Off");
    CHECK(r.nc()->panelValues().value("mix").toMap().value("text").toString() == "100 %");
    CHECK(r.nc()->panelValues().value("model_variant").toMap().value("text").toString() == "Auto");
    r.nc()->paramPosition("input_db", 1.0);  // top of the range
    CHECK(r.nc()->panelValues().value("input_db").toMap().value("text").toString() == "24.0 dB");
    CHECK(r.nstate() == "edited_after_fit");
    CHECK(r.inserts_on_track() == 0);  // staged
    r.nc()->paramStep("model_variant", 2);
    CHECK(r.nc()->panelValues().value("model_variant").toMap().value("text").toString() == "Eco");
    r.nc()->apply();
    CHECK(r.inserts_on_track() == 1);
    const model::Insert& ins = r.doc.snapshot().edit->tracks[0]->inserts[0];
    const model::InsertMix* mix = r.doc.snapshot().mix.find_insert(ins.id);
    CHECK(mix != nullptr && mix->state.has_value());
    if (mix == nullptr || !mix->state) return;
    bool input = false, variant = false;
    for (const auto& p : mix->params) {
        input = input || (p.key == "input_db" && p.value == 24.0f);
        variant = variant || (p.key == "model_variant" && p.value == 2.0f);
    }
    CHECK(input && variant);  // the values shown, including the edits
    tmc::PluginState st;
    CHECK(tmc::parse_state(read_file(r.session / mix->state->file), st).empty());
    CHECK(st.params[static_cast<std::size_t>(tmc::Param::InputDb)] == 24.0f);
}

void a_new_window_session_starts_empty() {
    Rig r;
    r.get_ready();
    r.nc()->match();
    r.run_to_end();
    CHECK(r.nview().value("showResult").toBool());
    r.c->open(0);
    CHECK(!r.nview().value("showResult").toBool() && r.nstate() == "none");
    CHECK(r.nview().value("toneStatus").toString() ==
          "No model fitted yet: the plugin is bypassed and the signal passes through.");
    CHECK(r.nc()->notice().isEmpty());
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    register_types();
    a_fit_walks_from_files_to_apply_as_one_undo_step();
    a_refused_model_is_a_held_notice();
    an_engine_without_plugin_files_is_said_on_apply();
    cancel_leaves_the_session_untouched_and_keep_best_writes_on_press();
    a_cancel_that_did_not_beat_the_baseline_offers_nothing();
    the_refusals_leave_the_strip_as_it_was();
    gpu_unavailable_asks_before_the_cpu();
    a_dry_file_selects_paired_capture_and_the_request_carries_it();
    the_tone_tab_edits_are_staged_until_apply();
    a_new_window_session_starts_empty();
    if (failures == 0) std::printf("%s: all passed\n", "test_ui_tone_match_neural");
    return failures == 0 ? 0 : 1;
}
