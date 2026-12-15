// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AS Guitar Layer window's review (docs/design/guitar-layer.md): states,
// mute / delete / semitone shift / drag on the selection, the keys, the
// threshold that re-mutes only untouched notes, the render request carrying
// every edit, silence's held notice, cancel and failure, and reopening from a
// sidecar.
#include "layer_test_support.h"

using namespace sonora;
using namespace sonora::ui_guitar_layer;
using namespace sonora::ui_guitar_layer::test;

namespace {

int analysis_reviews_the_notes() {
    LayerModel m("12", "Gtr Bus");
    CHECK(m.state() == State::Empty && m.can_analyze() && !m.can_render());
    const AnalyzeRequest r = m.analyze_request();
    CHECK(r.strip_id == "12" && r.strip_name == "Gtr Bus" && r.threshold == 0.6);
    m.begin_analyze();
    CHECK(m.busy() && !m.can_analyze());
    m.finish(document(api::testing::fake_layer_analysis()));
    CHECK(m.state() == State::Reviewed && m.document().notes.size() == 6);
    CHECK(m.status() == "6 notes, 5 sounding, 1 muted");
    CHECK(m.can_render());
    return 0;
}

int edits_follow_the_selection() {
    LayerModel m = reviewed();
    CHECK(!m.key(Key::Mute));   // nothing selected
    m.select(0, false);
    m.select(2, true);
    CHECK(m.key(Key::Mute));
    CHECK(m.document().notes[0].muted && m.document().notes[2].muted);
    CHECK(m.document().notes[0].user_edited);
    CHECK(m.key(Key::Mute));    // all selected muted: unmute
    CHECK(!m.document().notes[0].muted);
    CHECK(m.key(Key::Up));
    CHECK(m.document().notes[0].voices[0].semitone == -28);
    CHECK(m.document().notes[0].voices[0].hz == api::layer_semitone_hz(-28));
    CHECK(m.key(Key::Down) && m.document().notes[0].voices[0].semitone == -29);
    CHECK(m.key(Key::Delete));
    CHECK(m.document().notes.size() == 4);
    CHECK(m.key(Key::SelectAll) && m.key(Key::Escape) && !m.key(Key::Escape));
    return 0;
}

int drag_is_clamped() {
    LayerModel m = reviewed();
    const auto& n = m.document().notes;
    // Before its neighbour's start, past the end, shorter than 10 ms.
    CHECK(m.set_span(2, n[1].start - 4800, n[2].end));
    CHECK(n[2].start == n[1].start);
    CHECK(m.set_span(5, n[5].start, m.document().length + 999));
    CHECK(n[5].end == m.document().length);
    CHECK(m.set_span(3, n[3].start, n[3].start + 3));
    CHECK(n[3].end - n[3].start == 480);
    CHECK(!m.set_span(99, 0, 10));
    std::string why;
    CHECK(api::validate_layer_analysis(m.document(), why));
    return 0;
}

int threshold_keeps_the_users_choice() {
    LayerModel m = reviewed();
    m.select(5, false);
    m.toggle_mute();   // the low-confidence chord, unmuted by hand
    CHECK(!m.document().notes[5].muted);
    m.set(Setting::Threshold, 0.9);
    CHECK(!m.document().notes[5].muted);
    CHECK(m.document().notes[1].muted);   // 0.81, untouched
    m.set(Setting::Level, -99.0);
    CHECK(m.get(Setting::Level) == api::kMinLayerLevelDb);
    m.set(Setting::LowCut, 180.0);
    CHECK(m.get(Setting::LowCut) == 180.0);
    return 0;
}

int render_carries_the_edits() {
    LayerModel m = reviewed();
    m.select(4, false);
    m.toggle_mute();
    m.set(Setting::Presence, 3.0);
    m.set_reference("/refs/clean.wav");
    RenderRequest r;
    CHECK(m.make_render_request(r));
    CHECK(r.strip_id == "12" && r.reference_path == "/refs/clean.wav");
    api::LayerAnalysis sent;
    std::string why;
    CHECK(api::decode_layer_analysis(r.document_json, sent, why));
    CHECK(sent.notes[4].muted && sent.settings.presence_db == 3.0 && !sent.render.rendered());
    m.begin_render();
    CHECK(m.state() == State::Rendering);
    api::LayerAnalysis back = sent;
    back.render = api::testing::fake_rendered_layer().render;
    m.finish(document(back));
    CHECK(m.state() == State::Placing && m.document().render.rendered());
    m.on_placed();
    CHECK(m.state() == State::Rendered);
    CHECK(m.status() == "Placed on Gtr Bus Layer. Undo removes it.");
    m.select(0, false);
    m.toggle_mute();
    CHECK(m.state() == State::Reviewed);   // edited since the render
    return 0;
}

// QA 8.5: silence gives no notes, Render is off, the notice is held.
int silence_is_said_and_held() {
    LayerModel m("12", "Gtr Bus");
    api::LayerAnalysis a = api::testing::fake_layer_analysis();
    a.notes.clear();
    m.begin_analyze();
    m.finish(document(a));
    CHECK(m.state() == State::NoNotes && !m.can_render());
    CHECK(m.notice().find("No notes") == 0);
    RenderRequest r;
    CHECK(!m.make_render_request(r));
    return 0;
}

int cancel_and_failure() {
    LayerModel m("12", "Gtr Bus");
    m.begin_analyze();
    LayerOutcome c;
    c.kind = LayerOutcome::Kind::Cancelled;
    m.finish(c);
    CHECK(m.state() == State::Empty && m.notice().empty());
    m.begin_analyze();
    LayerOutcome f;
    f.kind = LayerOutcome::Kind::Failed;
    f.message = "the guitar could not be rendered";
    m.finish(f);
    CHECK(m.state() == State::Failed && m.notice() == f.message && m.can_analyze());
    LayerModel r = reviewed();
    r.begin_render();
    LayerOutcome bad = document(api::testing::fake_layer_analysis());   // no render names
    r.finish(bad);
    CHECK(r.state() == State::Reviewed && !r.notice().empty());
    r.begin_render();
    r.finish(f);
    CHECK(r.state() == State::Reviewed && r.document().notes.size() == 6);
    return 0;
}

// QA 8.2: reopened from the sidecar, edited, rendered again.
int reopen_from_sidecar() {
    LayerModel m("12", "Gtr Bus");
    std::string why;
    CHECK(!m.open_sidecar("{", why));
    CHECK(m.open_sidecar(api::encode_layer_analysis(api::testing::fake_rendered_layer()), why));
    CHECK(m.state() == State::Rendered && m.can_render());
    m.set(Setting::Level, -6.0);
    RenderRequest r;
    CHECK(m.make_render_request(r));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += analysis_reviews_the_notes();
    failed += edits_follow_the_selection();
    failed += drag_is_clamped();
    failed += threshold_keeps_the_users_choice();
    failed += render_carries_the_edits();
    failed += silence_is_said_and_held();
    failed += cancel_and_failure();
    failed += reopen_from_sidecar();
    std::printf("%s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
