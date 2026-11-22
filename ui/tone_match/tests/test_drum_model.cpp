// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Tone Match Drum window's states (docs/design/tone-match-drum.md section
// 6), its meters, hit strips and chain cards, and the rule that a result
// belongs to the inputs it was made from. The guitar model is unchanged: it
// still refuses kick and snare, because it runs the guitar pass.
#include "sonora/ui_tone_match/drum_chain.h"
#include "sonora/ui_tone_match/drum_fakes.h"
#include "sonora/ui_tone_match/drum_model.h"
#include "sonora/ui_tone_match/drum_meters.h"
#include "sonora/ui_tone_match/tone_match_apply.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
using namespace sonora::ui_tone_match::test;
namespace analyze = sonora::analyze;
namespace tmc = sonora::tonematch;

namespace {

constexpr auto kKick = analyze::InstrumentClass::Kick;
constexpr auto kSnare = analyze::InstrumentClass::Snare;

struct Rig {
    ToneMatchModel base{config()};
    DrumModel dm{base, DrumConfig{kKick, 10}};
    void ready() { make_ready(base); }
    void run(const DrumOutcome& o) {
        dm.begin_run();
        dm.finish(o);
    }
};

int test_input_states_say_drum() {
    Rig r;
    CHECK(r.dm.view().state == DrumState::Empty);
    r.base.load_reference(make_ref());
    CHECK_EQ_STR(r.dm.view().status, "Mark 5 to 30 s where the kick plays.");
    r.base.use_region();
    DrumView v = r.dm.view();
    CHECK(v.state == DrumState::NoSource);
    CHECK_EQ_STR(v.status, "Choose the audio file of your kick track.");
    CHECK(v.enabled.choose_track && !v.enabled.match);
    r.base.set_di("/takes/kick.wav", 20.0);
    v = r.dm.view();
    CHECK(v.state == DrumState::Ready);
    CHECK_EQ_STR(v.status, "Ready. Match runs offline; no network.");
    CHECK_EQ_STR(v.source_text, "Your kick track  kick.wav  (20.0 s)");
    CHECK(v.enabled.match && v.enabled.class_select);
    return 0;
}

int test_class_is_kick_or_snare_only() {
    Rig r;
    CHECK(!r.dm.set_class(analyze::InstrumentClass::Guitar));
    CHECK(r.dm.set_class(kSnare));
    CHECK_EQ_STR(r.dm.view().title, "Tone Match Drum  -  Snare");
    // The guitar model keeps refusing the drums: it runs the guitar pass.
    CHECK(!r.base.set_class(kSnare));
    return 0;
}

int test_request_carries_the_inputs() {
    Rig r;
    r.ready();
    r.dm.set_class(kSnare);
    DrumRequest q;
    CHECK(r.dm.make_request(q));
    CHECK(q.cls == kSnare && q.track_path == "/takes/Tone Match DI 3.wav" && q.reference_path == "/refs/my-reference-file.wav");
    CHECK(q.isolate == analyze::IsolateMode::Hpss && !q.force_mix && !q.force_isolated && q.good_enough);
    r.dm.set_force_mix(true);
    CHECK(r.dm.make_request(q) && q.force_mix);
    r.base.set_isolation_on(false);
    r.dm.set_force_mix(false);
    CHECK(r.dm.make_request(q) && q.force_isolated && q.isolate == analyze::IsolateMode::None);
    return 0;
}

int test_searching_shows_best_so_far_in_tolerances() {
    Rig r;
    r.ready();
    r.dm.begin_run();
    DrumProgress p;
    p.known = true;
    p.evaluation = 30;
    p.budget = 200;
    p.best = drum_residuals(kKick, 0.5);
    r.dm.on_progress(p);
    const DrumView v = r.dm.view();
    CHECK(v.state == DrumState::Searching && v.enabled.stop && !v.enabled.match);
    CHECK_EQ_STR(v.progress_text, "Evaluations 30 / 200");
    CHECK_EQ_STR(v.chain_title, "PROPOSED CHAIN - best so far");
    CHECK(v.meters.size() == 7 && v.meters[0].best_so_far);
    CHECK_EQ_STR(v.meters[0].readout, "0.50 x tolerance");  // not a unit the score does not have
    return 0;
}

int test_matched_result() {
    Rig r;
    r.ready();
    r.run(drum_report_outcome(kKick, 0.5));
    const DrumView v = r.dm.view();
    CHECK(v.state == DrumState::Matched);
    CHECK_EQ_STR(v.status, "Matched: every feature within tolerance for this tier.");
    CHECK(v.show_badge && v.badge.key == "matched");
    CHECK(v.within_count == 7 && v.cards.size() == 6);
    CHECK(v.enabled.apply && !v.enabled.match);
    CHECK_EQ_STR(v.mode_text, "Isolated stem: up to Matched");
    return 0;
}

int test_partly_matched_and_not_reached() {
    Rig r;
    r.ready();
    r.run(drum_report_outcome(kKick, 3.0, tmc::Tier::Approximate, tmc::Mode::Mix));
    DrumView v = r.dm.view();
    CHECK(v.state == DrumState::PartlyMatched);
    CHECK(v.status.find("Residuals show what the chain cannot reach.") != std::string::npos);
    CHECK_EQ_STR(v.mode_text, "Mixed song: at most Approximate");
    Rig n;
    n.ready();
    n.run(drum_report_outcome(kKick, 3.0, tmc::Tier::NotReached));
    v = n.dm.view();
    CHECK(v.state == DrumState::NotReached && v.badge.key == "not_reached");
    return 0;
}

int test_body_pitch_is_a_residual_never_a_verdict() {
    Rig r;
    r.ready();
    DrumOutcome o = drum_report_outcome(kKick, 0.5);
    analyze::FeatureRow f;
    f.name = "body.f0_hz";
    f.unit = "ratio";
    f.residual = 0.17f;
    f.gate = 0.03f;
    f.reason = "Body pitch: reference 52 Hz, yours 61 Hz - only Voice can reach it";
    o.result.report.fit.features.push_back(f);
    r.run(o);
    const DrumView v = r.dm.view();
    CHECK_EQ_STR(v.body_pitch_note, f.reason);
    CHECK(v.tier_notes.empty() && v.state == DrumState::Matched);
    return 0;
}

int test_hit_strips() {
    Rig r;
    r.ready();
    r.run(drum_report_outcome(kKick, 0.5));
    const DrumView v = r.dm.view();
    CHECK(v.show_hits);
    CHECK_EQ_STR(v.owner_hits.count_text, "8 used of 10 hits (min 4)");
    CHECK_EQ_STR(v.owner_hits.chips[0].label, "1  1.00 s");
    CHECK(v.owner_hits.chips[8].number == 0 && !v.owner_hits.chips[8].used);
    CHECK_EQ_STR(v.owner_hits.chips[8].reason, "cymbal crash in the window");  // verbatim
    CHECK_EQ_STR(v.reference_hits.count_text, "8 used of 9 hits (min 4)");
    return 0;
}

int test_failures() {
    Rig r;
    r.ready();
    DrumOutcome f;
    f.kind = DrumOutcome::Kind::Failed;
    f.message = "too few clean hits in the reference (3 of 4 needed): pick another region";
    r.run(f);
    DrumView v = r.dm.view();
    CHECK(v.state == DrumState::TooFewHits && v.held && v.enabled.match);
    CHECK_EQ_STR(v.status, "Too few clean hits in the reference (3 of 4 needed): pick another region");
    f.message = "your track: unreadable";
    r.dm.begin_run();
    r.dm.finish(f);
    v = r.dm.view();
    CHECK(v.state == DrumState::Error && v.held);
    CHECK_EQ_STR(v.status, "Match failed: your track: unreadable");
    DrumOutcome c;
    c.kind = DrumOutcome::Kind::Cancelled;
    r.dm.begin_run();
    r.dm.finish(c);
    CHECK_EQ_STR(r.dm.view().status, "Search stopped. Nothing is written to the track.");
    c.kind = DrumOutcome::Kind::Interrupted;
    r.dm.begin_run();
    r.dm.finish(c);
    CHECK(r.dm.view().state == DrumState::Interrupted && r.dm.view().held);
    return 0;
}

int test_changing_an_input_drops_the_result() {
    Rig r;
    r.ready();
    r.run(drum_report_outcome(kKick, 0.5));
    CHECK(r.dm.has_result());
    r.base.drag_end(24.0);
    CHECK(!r.dm.has_result() && r.dm.view().state == DrumState::Ready);
    r.run(drum_report_outcome(kKick, 0.5));
    CHECK(r.dm.set_class(kSnare) && !r.dm.has_result());
    r.run(drum_report_outcome(kSnare, 0.5));
    r.dm.set_force_mix(true);
    CHECK(!r.dm.has_result());
    return 0;
}

int test_edit_apply_and_slots() {
    Rig r;
    r.ready();
    r.run(drum_report_outcome(kKick, 0.5));
    CHECK(r.dm.edit_param(0, "threshold", -500.0));  // clamped to the gate's range
    CHECK(r.dm.proposal().steps[0].params[0].value == -80.0);
    CHECK(!r.dm.edit_param(0, "nope", 1.0) && !r.dm.edit_param(99, "threshold", 1.0));
    DrumView v = r.dm.view();
    CHECK(v.state == DrumState::Edited && v.cards[0].edited && v.meters[0].greyed);
    CHECK(v.enabled.apply);
    r.dm.mark_applied();
    v = r.dm.view();
    CHECK(v.state == DrumState::Applied && v.enabled.open_insert_panel && !v.enabled.apply);
    Rig s;
    s.ready();
    s.dm.set_free_slots(3);
    s.run(drum_report_outcome(kKick, 0.5));
    v = s.dm.view();
    CHECK(v.state == DrumState::NotEnoughSlots && v.held && !v.enabled.apply);
    CHECK_EQ_STR(v.status, "Needs 6 free insert slots; this track has 3.");
    return 0;
}

int test_cards_and_cells() {
    const auto p = drum_proposal(kKick, 0.5);
    const auto cards = build_drum_cards(p, {});
    const char* roles[] = {"Gate", "Pre EQ", "Transient", "Compressor", "Saturator", "Post EQ"};
    CHECK(cards.size() == 6);
    for (std::size_t i = 0; i < 6; ++i) CHECK_EQ_STR(cards[i].role, roles[i]);
    CHECK_EQ_STR(cards[0].readout1, "Threshold -42.0 dB");
    CHECK_EQ_STR(cards[2].readout2, "Sustain -3.0 dB");
    CHECK_EQ_STR(cards[3].readout2, "Ratio 4.0:1");
    CHECK_EQ_STR(cards[0].name, "Gate");
    ToneMatchModel base(config());
    DrumModel dm(base, DrumConfig{kKick, 10});
    make_ready(base);
    dm.begin_run();
    dm.finish(drum_report_outcome(kKick, 0.5));
    const auto sections = dm.sections(2);
    CHECK(sections.size() == 1 && sections[0].params.size() == 2);
    CHECK_EQ_STR(sections[0].params[0].name, "Attack");
    CHECK_EQ_STR(sections[0].params[0].unit, "dB");  // not the gate's ms
    CHECK_EQ_STR(drum_apply_label(kSnare), "Tone Match: snare");
    return 0;
}

int test_meters_per_class() {
    const auto k = build_drum_meters(kKick, drum_residuals(kKick, 1.5), false, false);
    const auto s = build_drum_meters(kSnare, drum_residuals(kSnare, 0.5), false, false);
    CHECK(k.size() == 7 && s.size() == 7);
    CHECK_EQ_STR(k[2].name, "Sub");
    CHECK_EQ_STR(s[2].name, "Wires");
    CHECK_EQ_STR(s[3].name, "Ring");
    CHECK(k[0].tone == Tone::Close && s[0].tone == Tone::Within);
    CHECK(s[2].rows.size() == 2);  // level and flatness
    CHECK_EQ_STR(k[4].rows[0].tolerance, "15 %");  // decay is relative
    const auto none = build_drum_meters(kKick, {}, false, false);
    CHECK_EQ_STR(none[0].readout, "not measured");
    CHECK(build_drum_meters(analyze::InstrumentClass::Guitar, {}, false, false).empty());
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_input_states_say_drum();
    rc |= test_class_is_kick_or_snare_only();
    rc |= test_request_carries_the_inputs();
    rc |= test_searching_shows_best_so_far_in_tolerances();
    rc |= test_matched_result();
    rc |= test_partly_matched_and_not_reached();
    rc |= test_body_pitch_is_a_residual_never_a_verdict();
    rc |= test_hit_strips();
    rc |= test_failures();
    rc |= test_changing_an_input_drops_the_result();
    rc |= test_edit_apply_and_slots();
    rc |= test_cards_and_cells();
    rc |= test_meters_per_class();
    if (!rc) std::puts("ui_tone_match drum model: ok");
    return rc;
}
