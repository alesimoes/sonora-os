// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every state of the Harmony tab (spec 4.2) and the rules behind them: the
// key below 0.5 refuses Render until confirmed, no shifter refuses instead of
// writing unshifted copies, an edit drops stale renders, and the vibrato
// control is shown but never applied.
#include "vocal_glue_test_support.h"

using namespace sonora::ui_vocal_glue;
using namespace sonora::ui_vocal_glue::test;
namespace analyze = sonora::analyze;

namespace {

HarmonyConfig config(bool preview = true) {
    HarmonyConfig c;
    c.lead_name = "Lead Vox";
    c.preview_available = preview;
    return c;
}

HarmonyModel with_key(double confidence, bool preview = true) {
    HarmonyModel m(config(preview));
    m.begin_detect();
    m.on_key(key_of(2, false, confidence));
    return m;
}

JobOutcome rendered_outcome(HarmonyModel& m) {
    analyze::HarmonySpec spec;
    m.make_spec(spec);
    JobOutcome o;
    o.kind = JobOutcome::Kind::Done;
    o.harmony = harmony_report(spec);
    return o;
}

int no_vocal() {
    HarmonyModel m(HarmonyConfig{});
    const HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::NoVocal);
    CHECK_EQ_STR(v.status, "Select a vocal track to start.");
    CHECK(!v.enabled.render && !v.enabled.detect_key && v.enabled.choose_track && v.enabled.help);
    return 0;
}

int an_unusable_lead_refuses_and_says_why() {
    HarmonyConfig c = config();
    c.lead_problem = "Consolidate the track first.";
    HarmonyModel m(c);
    m.on_key(key_of(2, false, 0.9));
    const HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::LeadUnusable);
    CHECK_EQ_STR(v.status, "Consolidate the track first.");
    CHECK(v.alarm && !v.enabled.render && !v.enabled.detect_key);
    std::string why;
    CHECK(!m.render_allowed(why) && why == "Consolidate the track first.");
    return 0;
}

int detecting_allows_only_cancel() {
    HarmonyModel m(config());
    CHECK(m.view().state == HarmonyState::KeyUnknown);
    CHECK(m.view().enabled.detect_key);
    m.begin_detect();
    const HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::KeyDetecting);
    CHECK_EQ_STR(v.status, "Detecting the key from the mix and the vocal.");
    CHECK_EQ_STR(v.key_text, "detecting");
    CHECK(v.enabled.cancel && !v.enabled.render && !v.enabled.presets && !v.enabled.key_controls && !v.enabled.close);
    return 0;
}

int key_certain_then_ready() {
    HarmonyModel m = with_key(0.82);
    HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::KeyCertain);
    CHECK_EQ_STR(v.status, "D major, confidence 0.82. Confirm it or choose another key.");
    CHECK_EQ_STR(v.key_text, "D major");
    CHECK_EQ_STR(v.confidence_text, "confidence 0.82");
    CHECK(v.enabled.render && v.enabled.confirm && !v.held);
    CHECK_EQ_STR(v.render_label, "Render 2 voices");
    m.set_level(0, -10.0);
    v = m.view();
    CHECK(v.state == HarmonyState::Ready);
    CHECK_EQ_STR(v.status, "Ready. The lead's file is never written; voices are new files.");
    return 0;
}

int uncertain_key_refuses_render_until_confirmed() {
    HarmonyModel m = with_key(0.41);
    HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::KeyUncertain);
    CHECK_EQ_STR(v.status, "Key is uncertain (0.41). Confirm or choose the key to render.");
    CHECK_EQ_STR(v.key_text, "Key uncertain");
    CHECK(v.uncertain && v.caution && v.held);
    CHECK(!v.enabled.render && v.enabled.confirm && v.enabled.use_detected && v.enabled.key_controls);
    std::string why;
    CHECK(!m.render_allowed(why));
    CHECK(why.find("confirm") != std::string::npos);
    m.confirm_key();
    v = m.view();
    CHECK(v.state == HarmonyState::KeyConfirmed);
    CHECK_EQ_STR(v.status, "Key confirmed: D major.");
    CHECK_EQ_STR(v.key_label, "confirmed");
    CHECK(v.enabled.render && !v.enabled.confirm);
    analyze::HarmonySpec spec;
    CHECK(m.make_spec(spec) && spec.key_confirmed);
    return 0;
}

int choosing_a_key_counts_as_confirmed() {
    HarmonyModel m = with_key(0.30);
    m.set_key(9, true);
    const HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::KeyConfirmed);
    CHECK_EQ_STR(v.key_text, "A minor");
    CHECK_EQ_STR(v.confidence_text, "chosen by you");
    CHECK(v.enabled.render);
    m.use_detected();
    CHECK(m.view().state == HarmonyState::KeyUncertain);
    CHECK(!m.view().enabled.render);
    return 0;
}

int key_detection_failure() {
    HarmonyModel m(config());
    m.begin_detect();
    m.on_key_failed("the mix cannot be read");
    const HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::KeyFailed);
    CHECK_EQ_STR(v.status, "Key detection failed: the mix cannot be read. Choose the key to render.");
    CHECK(v.alarm && !v.enabled.render && v.enabled.key_controls);
    m.set_key(0, false);
    CHECK(m.view().enabled.render);
    return 0;
}

int no_shifter_refuses() {
    HarmonyConfig c = config();
    c.shifter_available = false;
    HarmonyModel m(c);
    m.on_key(key_of(2, false, 0.9));
    const HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::NoShifter);
    CHECK_EQ_STR(v.status, "No pitch shifter installed: harmony refuses instead of writing unshifted copies.");
    CHECK(v.alarm && v.held && !v.enabled.render && v.enabled.voices && v.enabled.presets);
    // Learned from the analyzer's own refusal.
    HarmonyModel n = with_key(0.9);
    n.begin_render("/out", "/v/lead.wav");
    JobOutcome o;
    o.kind = JobOutcome::Kind::Failed;
    o.message = "sonora-analyze: harmony: no pitch shifter was built into this sonora-analyze";
    n.finish(o);
    CHECK(n.view().state == HarmonyState::NoShifter && !n.view().enabled.render);
    return 0;
}

int no_voice() {
    HarmonyModel m = with_key(0.9);
    m.set_voice_use(0, false);
    m.set_voice_use(1, false);
    const HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::NoVoice);
    CHECK_EQ_STR(v.status, "Turn on at least one voice.");
    CHECK(!v.enabled.render && v.enabled.add_voice);
    return 0;
}

int render_flow_and_added() {
    HarmonyModel m = with_key(0.9);
    m.begin_render("/jobs/1", "/s/Audio Files/Lead Vox.wav");
    JobProgress p;
    p.known = true;
    p.fraction = 0.4;
    m.on_progress(p);
    HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::Rendering);
    CHECK_EQ_STR(v.status, "Rendering 2 voices. The lead is not changed.");
    CHECK(v.show_progress && v.progress > 0.39 && v.progress < 0.41);
    CHECK_EQ_STR(v.progress_text, "Shifting the voices: 40 %");
    CHECK(v.enabled.cancel && !v.enabled.render && !v.enabled.add_tracks && !v.enabled.close);

    m.finish(rendered_outcome(m));
    v = m.view();
    CHECK(v.state == HarmonyState::Rendered);
    CHECK_EQ_STR(v.status, "Rendered 2 voices. Preview them, then add them as tracks.");
    CHECK(v.enabled.preview && v.enabled.add_tracks && v.enabled.render);
    CHECK(m.rendered_voices().size() == 2);
    CHECK_EQ_STR(m.rendered_voices()[0].path, "/jobs/1/vocal_harmony_1.wav");
    CHECK_EQ_STR(m.rendered_voices()[0].name, "Lead Vox Harmony 1");
    CHECK(m.rendered_voices()[0].pan > 0.39 && m.rendered_voices()[1].pan < -0.39);
    CHECK_EQ_STR(m.preview_path(), "/jobs/1/Lead_Vox_harmony_preview.wav");
    CHECK_EQ_STR(v.notes_text, "Notes: 3 out-of-scale notes follow the lead at -6 dB.");

    m.mark_added(2);
    v = m.view();
    CHECK(v.state == HarmonyState::Added);
    CHECK_EQ_STR(v.status, "Added as one folder of 2 tracks. Undo removes them.");
    CHECK_EQ_STR(v.folder_name, "Lead Vox Harmony");
    CHECK(v.enabled.open_folder);
    return 0;
}

int no_preview_path_is_said() {
    HarmonyModel m = with_key(0.9, false);
    m.begin_render("/jobs/1", "/v/lead.wav");
    m.finish(rendered_outcome(m));
    const HarmonyView v = m.view();
    CHECK(!v.enabled.preview && v.enabled.add_tracks);
    CHECK(!v.preview_note.empty());
    CHECK_EQ_STR(v.status, "Rendered 2 voices. Add them as tracks to hear them.");
    return 0;
}

int an_edit_drops_the_rendered_voices() {
    HarmonyModel m = with_key(0.9);
    m.begin_render("/jobs/1", "/v/lead.wav");
    m.finish(rendered_outcome(m));
    CHECK(m.rendered());
    m.set_degree(0, 4);
    CHECK(!m.rendered() && m.preview_path().empty());
    const HarmonyView v = m.view();
    CHECK(!v.enabled.preview && !v.enabled.add_tracks && v.preset == -1);
    CHECK(v.voices[0].degree == 4 && v.voices[0].interval_text == "+4 fifth above");
    return 0;
}

int cancelled_and_failed_renders() {
    HarmonyModel m = with_key(0.9);
    m.begin_render("/jobs/1", "/v/lead.wav");
    JobOutcome o;
    o.kind = JobOutcome::Kind::Cancelled;
    m.finish(o);
    HarmonyView v = m.view();
    CHECK(v.state == HarmonyState::RenderInterrupted);
    CHECK_EQ_STR(v.status, "Render stopped. No voice was added; the lead is unchanged.");
    CHECK(!m.rendered() && v.enabled.render && v.held);
    m.begin_render("/jobs/1", "/v/lead.wav");
    o.kind = JobOutcome::Kind::Failed;
    o.message = "the vocal cannot be read";
    m.finish(o);
    v = m.view();
    CHECK(v.state == HarmonyState::RenderFailed);
    CHECK_EQ_STR(v.status, "Render failed: the vocal cannot be read");
    CHECK(v.alarm && v.enabled.render);
    return 0;
}

int voices_presets_and_limits() {
    HarmonyModel m = with_key(0.9);
    CHECK(m.view().voices.size() == 2 && m.view().voices[0].degree == 2 && m.view().voices[1].degree == -5);
    CHECK_EQ_STR(m.view().voices[0].interval_text, "+2 third above");
    CHECK_EQ_STR(m.view().voices[1].interval_text, "-5 sixth below");
    CHECK_EQ_STR(m.view().voices[0].pan_text, "R 40 %");
    CHECK_EQ_STR(m.view().voices[1].pan_text, "L 40 %");
    CHECK_EQ_STR(m.view().voices[0].level_text, "-12.0 dB");
    m.apply_preset(static_cast<int>(analyze::HarmonyPreset::OctaveDownFifth));
    CHECK(m.view().voices[0].degree == -7 && m.view().voices[1].degree == 4 && m.view().preset == 3);
    m.apply_preset(static_cast<int>(analyze::HarmonyPreset::UnisonDouble));
    CHECK(m.view().voices.size() == 1 && m.view().voices[0].degree == 0);
    CHECK_EQ_STR(m.view().voice_count_text, "1 of 4");
    while (m.add_voice()) {
    }
    CHECK(m.view().voices.size() == 4 && !m.view().enabled.add_voice);
    CHECK_EQ_STR(m.view().voice_count_text, "4 of 4");
    // Ranges clamp; nothing wraps or passes through.
    m.set_level(0, -90.0);
    m.set_pan(0, 3.0);
    m.set_low_cut(5.0);
    m.set_formant(9.0);
    analyze::HarmonySpec spec;
    CHECK(m.make_spec(spec));
    CHECK(spec.voices[0].level_db == -40.0 && spec.voices[0].pan == 1.0);
    CHECK(spec.voices[0].low_cut_hz == 20.0 && spec.voices[3].formant_st == 2.0);
    return 0;
}

int vibrato_is_shown_and_not_applied() {
    HarmonyModel m = with_key(0.9);
    CHECK(!m.set_vibrato(0, 1.0));
    const HarmonyView v = m.view();
    CHECK(v.vibrato_disabled);
    CHECK(v.voices[0].humanise_text.find("vibrato 0.6 (not applied)") != std::string::npos);
    CHECK_EQ_STR(v.warnings[0], "Formants are approximate. Vibrato is not applied in this version.");
    CHECK_EQ_STR(v.formants_label, "Formants: preserved");
    return 0;
}

int spec_has_only_the_voices_in_use() {
    HarmonyModel m = with_key(0.9);
    m.set_voice_use(1, false);
    analyze::HarmonySpec spec;
    CHECK(m.make_spec(spec) && spec.voices.size() == 1 && spec.voices[0].degree_offset == 2);
    CHECK(!spec.key_confirmed && spec.key.tonic == 2);
    CHECK_EQ_STR(m.view().render_label, "Render 1 voice");
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= no_vocal();
    rc |= an_unusable_lead_refuses_and_says_why();
    rc |= detecting_allows_only_cancel();
    rc |= key_certain_then_ready();
    rc |= uncertain_key_refuses_render_until_confirmed();
    rc |= choosing_a_key_counts_as_confirmed();
    rc |= key_detection_failure();
    rc |= no_shifter_refuses();
    rc |= no_voice();
    rc |= render_flow_and_added();
    rc |= no_preview_path_is_said();
    rc |= an_edit_drops_the_rendered_voices();
    rc |= cancelled_and_failed_renders();
    rc |= voices_presets_and_limits();
    rc |= vibrato_is_shown_and_not_applied();
    rc |= spec_has_only_the_voices_in_use();
    return rc;
}
