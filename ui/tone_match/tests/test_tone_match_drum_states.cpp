// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every state of docs/design/tone-match-drum.md section 6, with its exact
// status line and the controls it leaves enabled: the window is a drawing of
// this view, so a test per row is the test of the window. Also the rules of
// section 7: a result is dropped by the input it was made from, a cancelled
// run keeps nothing, a refusal is held.
#include "sonora/ui_tone_match/drum_fakes.h"
#include "sonora/ui_tone_match/drum_model.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
using namespace sonora::ui_tone_match::test;
namespace analyze = sonora::analyze;
namespace tonematch = sonora::tonematch;

namespace {

DrumConfig drum_config(int free_slots = 10) {
    DrumConfig c;
    c.track_name = "Kick";
    c.free_slots = free_slots;
    c.preview_available = true;
    return c;
}

// The loudest 20 s of the reference are its first, so the suggested region
// starts at 0 whatever the float sums do.
void make_ready(DrumMatchModel& m, ReferenceInfo ref = make_ref(60.0, 48000.0, 0.01, 0.0, 20.0)) {
    m.load_reference(std::move(ref));
    m.use_region();
    m.set_source("/takes/kick.wav", 42.1, 20.0);
}

DrumRunOutcome failed(const std::string& message) {
    DrumRunOutcome o;
    o.kind = DrumRunOutcome::Kind::Failed;
    o.message = message;
    return o;
}

void run_to(DrumMatchModel& m, const DrumRunOutcome& o) {
    m.begin_run();
    m.finish(o);
}

int test_the_input_states() {
    DrumMatchModel m(drum_config());
    CHECK(m.state() == DrumState::Empty);
    CHECK_EQ_STR(m.view().status, "Drop a reference audio file here, or choose a file.");
    CHECK(m.view().enabled.choose_file && m.view().enabled.class_select && m.view().enabled.help);
    CHECK(!m.view().enabled.match && !m.view().enabled.handles);

    ReferenceInfo bad;
    bad.name = "x.wav";
    bad.ok = false;
    m.load_reference(bad);
    CHECK(m.state() == DrumState::RefInvalid && m.view().held);
    CHECK_EQ_STR(m.view().status, "This file cannot be read as audio.");

    m.load_reference(make_ref(3.0));
    CHECK(m.state() == DrumState::RefTooShort);
    CHECK_EQ_STR(m.view().status, "The file is shorter than 5 s.");

    m.load_reference(make_ref());
    CHECK(m.state() == DrumState::NoRegion);
    CHECK(m.view().region_suggested && !m.view().region_confirmed);
    CHECK_EQ_STR(m.view().status, "Mark 5 to 30 s where the drum plays. The suggestion avoids dense parts.");
    CHECK(m.view().enabled.suggest && m.view().enabled.use_region && m.view().enabled.handles);

    m.use_region();
    CHECK(m.state() == DrumState::NoSource);
    CHECK(m.view().source_error && m.view().held);
    CHECK_EQ_STR(m.view().status,
                 "This track has no audio in the source region. Move the playhead or select another region.");
    CHECK(m.view().enabled.source);

    m.set_source("/takes/kick.wav", 42.1, 20.0);
    CHECK(m.state() == DrumState::Ready);
    CHECK_EQ_STR(m.view().status, "Ready. Match runs offline; no network.");
    CHECK_EQ_STR(m.view().source_text, "your track, 20.0 s from 42.1 s");
    CHECK(m.view().enabled.match);

    m.load_reference(make_ref(60.0, 44100.0));
    m.use_region();
    CHECK_EQ_STR(m.view().status, "Analysed at 48 kHz: the file is converted for the analysis.");

    DrumMatchModel s(drum_config());
    s.load_reference(make_ref(60.0, 48000.0, 0.0, 0.0, 0.0));
    s.use_region();
    CHECK(s.state() == DrumState::RegionSilent && s.view().held);
    CHECK_EQ_STR(s.view().status, "The region has no signal. Mark another region.");
    return 0;
}

int test_the_class_comes_from_the_name_and_the_operator_confirms() {
    bool known = false;
    CHECK(class_from_track_name("Kick In", known) == analyze::InstrumentClass::Kick && known);
    CHECK(class_from_track_name("SNR top", known) == analyze::InstrumentClass::Snare && known);
    CHECK(class_from_track_name("Snare Bottom 2", known) == analyze::InstrumentClass::Snare && known);
    class_from_track_name("Track 3", known);
    CHECK(!known);

    DrumConfig c = drum_config();
    c.track_name = "Track 3";
    DrumMatchModel m(c);
    make_ready(m);
    CHECK(m.state() == DrumState::NeedsClass);  // never a silent default
    CHECK_EQ_STR(m.view().status, "Choose Kick or Snare for this track.");
    CHECK(!m.view().class_hint.empty() && !m.view().enabled.match);
    m.set_class(analyze::InstrumentClass::Snare);
    CHECK(m.state() == DrumState::Ready && m.view().cls == "snare");
    CHECK_EQ_STR(m.view().title, "Tone Match Drum  -  Snare");
    m.set_class(analyze::InstrumentClass::Guitar);  // not a drum: refused
    CHECK(m.view().cls == "snare");
    return 0;
}

int test_running_shows_phase_and_step_and_no_eta() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    m.begin_run();
    CHECK(m.state() == DrumState::Running);
    CHECK(m.view().enabled.stop && !m.view().enabled.match && !m.view().enabled.cancel);
    CHECK_EQ_STR(m.view().progress_label, "Baseline, step 1 of 4");  // before the first line
    m.on_progress(fake_drum_progress(analyze::FitPhase::Shape, 3, 8));
    const DrumView v = m.view();
    CHECK_EQ_STR(v.progress_label, "Fitting Shape, step 2 of 4");
    CHECK_EQ_STR(v.status, "Fitting Shape, step 2 of 4. The best so far is shown.");
    CHECK(v.progress_fraction > 0.37 && v.progress_fraction < 0.38);  // step / total, never a time
    CHECK(v.status.find(" s remaining") == std::string::npos && v.status.find("ETA") == std::string::npos);
    CHECK(v.meters[0].best_so_far && v.meters[0].readout == "0.80");  // live, labelled best so far
    CHECK(v.meters[2].readout == "not measured");                      // never a zero
    m.on_progress(fake_drum_progress(analyze::FitPhase::Timbre, 5, 8));
    CHECK_EQ_STR(m.view().progress_label, "Fitting Timbre, step 3 of 4");
    m.on_progress(fake_drum_progress(analyze::FitPhase::Verifying, 8, 8));
    CHECK_EQ_STR(m.view().progress_label, "Verifying, step 4 of 4");
    return 0;
}

int test_matched_lists_the_features_and_the_pitch_as_a_residual() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    run_to(m, fake_drum_outcome());
    const DrumView v = m.view();
    CHECK(m.state() == DrumState::Matched && !v.held);
    CHECK_EQ_STR(v.status, "Matched: every feature within tolerance for this tier.");
    CHECK_EQ_STR(v.tier_text, "Matched (S)");
    CHECK(v.enabled.apply && v.enabled.apply_native && v.enabled.ab && v.enabled.cancel);
    CHECK(v.meters.size() == 7 && v.meters[0].id == "attack" && v.meters[2].id == "sub");  // kick: Sub, no Ring
    CHECK(v.meters[0].tone == Tone::Within && v.meters[0].word == "WITHIN");
    CHECK(v.meters[1].tone == Tone::Within);
    CHECK(v.meters[2].tone == Tone::None && v.meters[2].readout == "not measured");
    CHECK(v.show_pitch);
    CHECK(v.pitch.residual && v.pitch.word == "RESIDUAL" && v.pitch.tone == Tone::None);  // never a colour
    CHECK(v.pitch.note.find("only Voice can reach it") != std::string::npos);
    // The state's own words: Shape from the fit, Timbre kept.
    CHECK(v.shape.size() == 5 && !v.timbre.ghost && v.timbre.role == "TIMBRE (neural)");
    CHECK(v.voice.disabled && !v.voice.focusable && v.voice.name == "reserved");
    return 0;
}

int test_the_pitch_is_gated_like_any_row_only_with_voice() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    DrumRunOutcome o = fake_drum_outcome();
    o.report = analyze::fakes::fake_drum_report_with_voice();
    run_to(m, o);
    const DrumView v = m.view();
    CHECK(!v.pitch.residual && v.pitch.tone == Tone::Within && v.pitch.word == "WITHIN");
    return 0;
}

int test_partly_matched_counts_what_is_beyond() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    DrumRunOutcome o = fake_drum_outcome();
    o.report.fit.features.push_back({"decay_t20", "%", 12.0f, 10.0f, false, "Decay contaminated by room."});
    o.report.fit.features.push_back({"sub_level", "dB", 5.0f, 1.5f, false, "Sub is contaminated by bass."});
    run_to(m, o);
    const DrumView v = m.view();
    CHECK(m.state() == DrumState::PartlyMatched);
    CHECK_EQ_STR(v.status,
                 "Partly matched: 2 features beyond tolerance. Residuals show what the stages cannot reach.");
    CHECK(v.meters[4].id == "decay" && v.meters[4].tone == Tone::Close && v.meters[4].word == "CLOSE");
    CHECK(v.meters[2].id == "sub" && v.meters[2].tone == Tone::Beyond && v.meters[2].word == "BEYOND");
    CHECK(v.meters[2].note == "Sub is contaminated by bass.");
    CHECK(v.meters[2].fill == 1.0);  // distance / (2 x tolerance), capped
    CHECK(v.enabled.apply);
    return 0;
}

int test_the_snare_draws_ring_and_wires_not_sub() {
    DrumConfig c = drum_config();
    c.track_name = "Snare";
    DrumMatchModel m(c);
    make_ready(m);
    DrumRunOutcome o = fake_drum_outcome(analyze::InstrumentClass::Snare);
    o.report.fit.features.push_back({"ring_level", "dB", 1.0f, 1.5f, true, ""});
    o.report.fit.features.push_back({"sub_level", "dB", 1.0f, 1.5f, true, ""});  // not a snare row
    run_to(m, o);
    const DrumView v = m.view();
    bool ring = false, sub = false;
    for (const auto& g : v.meters) {
        ring = ring || g.id == "ring";
        sub = sub || g.id == "sub";
    }
    CHECK(ring && !sub);
    return 0;
}

int test_stopped_at_budget_and_not_reached() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    m.begin_run();
    m.on_progress(fake_drum_progress(analyze::FitPhase::Shape, 3, 8));
    DrumRunOutcome o = fake_drum_outcome();
    o.report.fit.stop = analyze::FitStop::Budget;
    m.finish(o);
    CHECK(m.state() == DrumState::StoppedAtBudget);
    CHECK_EQ_STR(m.view().status, "Stopped at budget: 1 of 4 steps finished. Best so far kept, not converged.");
    CHECK(m.view().enabled.apply);

    DrumMatchModel n(drum_config());
    make_ready(n);
    DrumRunOutcome nr = fake_drum_outcome();
    nr.report.fit.tier = tonematch::Tier::NotReached;
    nr.report.fit.kept = analyze::Kept::Chain;
    nr.report.fit.has_model = false;
    nr.state->has_timbre = false;
    run_to(n, nr);
    CHECK(n.state() == DrumState::NotReached);
    CHECK_EQ_STR(n.view().status,
                 "Not reached: the network did not beat the native chain. The better of the two is shown.");
    CHECK_EQ_STR(n.view().tier_text, "Not reached");
    CHECK(n.view().timbre.ghost && n.view().timbre.ghost_text == "Not fitted: Shape only.");
    CHECK(n.view().enabled.apply_native);
    return 0;
}

int test_the_analyzers_refusals_have_their_own_words() {
    DrumMatchModel a(drum_config());
    make_ready(a);
    run_to(a, failed("too few clean hits: 2 of 4 needed"));
    CHECK(a.state() == DrumState::TooFewHits && a.view().held);
    CHECK_EQ_STR(a.view().status, "Too few clean hits: 2 of 4 needed. Pick another region.");
    CHECK(a.view().enabled.handles && a.view().enabled.suggest && a.view().enabled.cancel && !a.view().enabled.match);

    DrumMatchModel b(drum_config());
    make_ready(b);
    run_to(b, failed("the reference does not look like a kick"));
    CHECK(b.state() == DrumState::ClassMismatch && b.view().class_caution);
    CHECK_EQ_STR(b.view().status,
                 "The reference does not look like a Kick: no low body found. Check the class or mark another region.");
    CHECK(b.view().enabled.class_select && b.view().enabled.handles && !b.view().enabled.match);
    b.set_class(analyze::InstrumentClass::Snare);  // an input changed: the refusal goes
    CHECK(b.state() == DrumState::Ready);

    DrumConfig c = drum_config();
    c.track_name = "Snare";
    DrumMatchModel s(c);
    make_ready(s);
    run_to(s, failed("the reference does not look like a snare"));
    CHECK_EQ_STR(s.view().status,
                 "The reference does not look like a Snare: no snare band found. Check the class or mark another region.");

    DrumMatchModel d(drum_config());
    make_ready(d);
    d.set_print("/p/print.wav", 9.0);
    d.set_case(DrumCase::Capture);
    run_to(d, failed("the print does not match the reference hits"));
    CHECK(d.state() == DrumState::PrintMismatch && d.view().print_error && d.view().held);
    CHECK_EQ_STR(d.view().status,
                 "The print does not match the reference hits. Choose the processed print of the same hits.");
    CHECK(d.view().enabled.print && d.view().enabled.mode && d.view().enabled.match);  // Choose file, M, retry

    DrumMatchModel e(drum_config());
    make_ready(e);
    run_to(e, failed("disk full"));
    CHECK(e.state() == DrumState::Error && e.view().held);
    CHECK_EQ_STR(e.view().status, "Match failed: disk full");
    CHECK(e.view().enabled.match);
    return 0;
}

int test_stop_and_interruption() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    DrumRunOutcome o;
    o.kind = DrumRunOutcome::Kind::Cancelled;
    run_to(m, o);
    CHECK(m.state() == DrumState::Cancelled && !m.has_result());  // nothing kept
    CHECK_EQ_STR(m.view().status, "Search stopped. Nothing is written to the track.");
    CHECK(m.view().enabled.match && !m.view().enabled.apply && !m.view().held);

    o.kind = DrumRunOutcome::Kind::Interrupted;
    run_to(m, o);
    CHECK(m.state() == DrumState::Interrupted && m.view().held);
    CHECK_EQ_STR(m.view().status,
                 "Search interrupted: the analyzer stopped before it wrote a report. No chain kept.");
    CHECK(m.view().enabled.match);
    return 0;
}

int test_the_stem_model_is_chosen_never_silently_replaced() {
    DrumConfig c = drum_config();
    c.stem_installed = false;
    DrumMatchModel m(c);
    make_ready(m);
    CHECK(!m.view().backend_stem);  // not installed: HPSS is the default
    CHECK_EQ_STR(m.view().isolation_note, "HPSS (local) limits the level to Approximate.");
    CHECK(m.view().isolation_note_caution);
    m.set_backend_stem(true);  // a stored choice with the model gone
    CHECK(m.state() == DrumState::StemMissing && m.view().backend_marked && m.view().held);
    CHECK_EQ_STR(m.view().status, "Drum stem model not installed. Choose HPSS (local) to continue.");
    CHECK(!m.view().enabled.match && m.view().enabled.backend_hpss && !m.view().enabled.backend_stem);
    m.set_backend_stem(false);
    CHECK(m.state() == DrumState::Ready);

    DrumConfig w = drum_config();
    w.stem_installed = true;
    w.stem_name = "Stem model 4";
    DrumMatchModel n(w);
    make_ready(n);
    CHECK(n.view().backend_stem && n.view().isolation_note.empty());  // the model, no HPSS warning
    CHECK(n.view().enabled.backend_stem);
    return 0;
}

int test_isolation_applies_to_a_mix_only_and_the_backend_is_named() {
    DrumConfig c = drum_config();
    c.stem_installed = true;
    c.stem_name = "Stem model 4";
    c.nc = [](const std::string& kind, const std::string&) { return kind == "isolation"; };
    DrumMatchModel m(c);
    make_ready(m);
    CHECK(m.view().nc_tag);  // the stem model's licence is non-commercial (ADR-0066)
    m.set_case(DrumCase::Isolated);
    CHECK_EQ_STR(m.view().isolation_note, "Not used: the reference is an isolated stem.");
    CHECK(!m.view().enabled.isolation && !m.view().nc_tag);
    m.set_case(DrumCase::Mix);
    CHECK(m.view().enabled.isolation);
    DrumRequest r;
    CHECK(m.make_request(r) && r.isolate == analyze::IsolateMode::Ml && r.mode == DrumCase::Mix);
    run_to(m, fake_drum_outcome(analyze::InstrumentClass::Kick, tonematch::Mode::Mix));
    CHECK_EQ_STR(m.view().used_backend, "Used: Stem model 4");
    CHECK(m.view().any_nc_tag && m.view().timbre.nc_tag);  // NC travels to the model fitted on its output

    DrumMatchModel h(drum_config());
    make_ready(h);
    h.set_case(DrumCase::Mix);
    run_to(h, fake_drum_outcome(analyze::InstrumentClass::Kick, tonematch::Mode::Mix));
    CHECK_EQ_STR(h.view().used_backend, "Used: HPSS (local)");
    CHECK(!h.view().nc_tag);
    return 0;
}

int test_the_case_segments_and_the_print() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    DrumView v = m.view();
    CHECK(v.modes.size() == 3 && v.modes[0].letter == "C" && v.modes[1].letter == "S" && v.modes[2].letter == "M");
    CHECK(v.modes[0].tier == "Exact capture" && v.modes[1].tier == "Matched" && v.modes[2].tier == "Approximate");
    CHECK(!v.modes[0].enabled && v.modes[1].enabled && v.modes[2].enabled);  // C needs the print
    m.set_case(DrumCase::Capture);                                           // refused without a print
    CHECK(!m.view().modes[0].selected);
    m.set_print("/p/print.wav", 9.5);
    m.set_case(DrumCase::Capture);
    v = m.view();
    CHECK(v.modes[0].enabled && v.modes[0].selected && v.print_visible);
    CHECK(v.print_text == "print.wav  (9.5 s)");
    DrumRequest r;
    CHECK(m.make_request(r) && r.mode == DrumCase::Capture && r.print_path == "/p/print.wav");
    CHECK_EQ_STR(m.view().isolation_note, "Not used: exact capture.");

    m.set_is_mix(true);  // forces M and disables S and C
    v = m.view();
    CHECK(v.is_mix && v.modes[2].selected && !v.modes[0].enabled && !v.modes[1].enabled && !v.print_visible);
    CHECK(m.make_request(r) && r.mode == DrumCase::Mix && r.print_path.empty());
    m.set_is_mix(false);
    CHECK(!m.view().is_mix && !m.view().modes[2].selected);  // back to auto

    DrumMatchModel d(drum_config());
    make_ready(d);
    run_to(d, fake_drum_outcome(analyze::InstrumentClass::Kick, tonematch::Mode::Mix));
    CHECK_EQ_STR(d.view().detected_text, "Detected: mixed song");
    DrumMatchModel e(drum_config());
    make_ready(e);
    run_to(e, fake_drum_outcome());
    CHECK_EQ_STR(e.view().detected_text, "Detected: isolated stem");
    return 0;
}

int test_the_hit_strip_and_exclusion() {
    DrumConfig c = drum_config();
    c.hits_available = true;
    DrumMatchModel m(c);
    make_ready(m);
    CHECK(m.needs_hits());
    CHECK(m.view().hits.empty());
    m.drag_start(8.0);
    CHECK(m.needs_hits());
    m.set_hits(analyze::fakes::fake_hit_map(analyze::InstrumentClass::Kick, 8));
    CHECK(!m.needs_hits());
    DrumView v = m.view();
    CHECK(v.hits.size() == 11);  // 8 used, 1 excluded by you, 2 ticks
    int chips = 0, ticks = 0;
    for (const auto& h : v.hits) (h.chip ? chips : ticks)++;
    CHECK(chips == 9 && ticks == 2);
    CHECK_EQ_STR(v.hits[0].label, "1  2.00 s");  // time from the region's start
    CHECK_EQ_STR(v.hit_count_text, "8 used of 9 clean (min 4)");
    CHECK(v.hits[10].reason == "excluded by you" && !v.hits[10].used && v.hits[10].chip);
    CHECK(v.enabled.hits);

    m.toggle_hit(0);
    v = m.view();
    CHECK(!v.hits[0].used && v.hits[0].reason == "excluded by you");
    CHECK_EQ_STR(v.hit_count_text, "7 used of 9 clean (min 4)");
    CHECK(m.hits_edited());
    CHECK_EQ_STR(v.status, "Ready. Match runs offline; no network.");  // nothing was run on the old set

    // A result is dropped when the hit set it was made from changes.
    run_to(m, fake_drum_outcome());
    CHECK(m.has_result());
    m.toggle_hit(0);
    CHECK(!m.has_result() && m.state() == DrumState::Ready);
    CHECK_EQ_STR(m.view().status, "Hit set changed: Match again to use it.");
    m.begin_run();  // a new run clears the note
    m.finish(failed("disk full"));
    CHECK(m.view().status != "Hit set changed: Match again to use it.");

    // Fewer than four used: no run, and the window says how many.
    DrumMatchModel few(c);
    make_ready(few);
    few.set_hits(analyze::fakes::fake_hit_map(analyze::InstrumentClass::Kick, 3));
    CHECK(few.state() == DrumState::TooFewHits);
    CHECK_EQ_STR(few.view().status, "Too few clean hits: 3 of 4 needed. Pick another region.");
    CHECK(!few.view().enabled.match);
    return 0;
}

int test_a_build_with_no_hit_extractor_says_so() {
    DrumMatchModel m(drum_config());  // hits_available false
    make_ready(m);
    const DrumView v = m.view();
    CHECK(!v.hits_available && !m.needs_hits());
    CHECK_EQ_STR(v.hits_note,
                 "Hit detection is not installed in this build: the analyzer picks the hits when Match runs.");
    CHECK(!v.hit_preview_available);
    return 0;
}

int test_an_input_change_drops_the_result() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    run_to(m, fake_drum_outcome());
    CHECK(m.has_result());
    m.drag_end(25.0);  // another region: a proposal for the old one would lie
    CHECK(!m.has_result() && m.state() == DrumState::Ready);
    run_to(m, fake_drum_outcome());
    m.set_class(analyze::InstrumentClass::Snare);
    CHECK(!m.has_result());
    run_to(m, fake_drum_outcome());
    m.set_source("/takes/other.wav", 3.0, 20.0);
    CHECK(!m.has_result());
    run_to(m, fake_drum_outcome());
    m.load_reference(make_ref());  // a new file clears region, hits and proposal
    CHECK(!m.has_result() && m.state() == DrumState::NoRegion);
    return 0;
}

int test_the_request_carries_what_the_window_shows() {
    DrumMatchModel m(drum_config());
    CHECK(!m.can_match());
    DrumRequest r;
    CHECK(!m.make_request(r));
    make_ready(m);
    m.drag_end(25.0);
    CHECK(m.make_request(r));
    CHECK(r.reference_path == "/refs/my-reference-file.wav" && r.track_path == "/takes/kick.wav");
    CHECK(r.cls == analyze::InstrumentClass::Kick && r.mode == DrumCase::Auto);
    CHECK(r.region_start_s == 0.0 && r.region_end_s == 25.0);
    CHECK(r.source_start_s == 42.1 && r.source_end_s > 62.0 && r.source_end_s < 62.2);
    CHECK(r.good_enough && r.hits_path.empty());
    m.set_good_enough(false);
    CHECK(m.make_request(r) && !r.good_enough);
    const auto args = tonematch_drum_args(r, "/tmp/report.json");
    CHECK(args[0] == "tonematch-drum" && args[2] == "--class" && args[3] == "kick");
    return 0;
}

int test_edits_apply_and_the_slots() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    run_to(m, fake_drum_outcome());
    CHECK(m.edit_param("comp_ratio", 100.0));  // clamped to the plugin's range, never beyond it
    CHECK(m.state_values().at(sonora::tonematch_drum::Param::CompRatio) == 20.0f);
    CHECK(m.state() == DrumState::Edited);
    CHECK_EQ_STR(m.view().status, "Edited after the match: the residuals are from the search, not from your edit.");
    CHECK(m.view().meters[0].greyed);
    bool dot = false;
    for (const auto& c : m.view().shape) dot = dot || (c.edited && c.role == "Compressor");
    CHECK(dot);
    CHECK(m.view().enabled.apply);
    CHECK(!m.edit_param("voice_blend", 0.5));  // Voice is not editable here
    CHECK(!m.edit_param("input_db", 3.0));     // not a Shape value

    m.mark_applied();
    CHECK(m.state() == DrumState::Applied);
    CHECK_EQ_STR(m.view().status, "Applied as one undo step. Undo restores the track's inserts.");
    const DrumEnabled e = m.view().enabled;
    CHECK(e.open_insert_panel && e.close && !e.apply && !e.match);
    return 0;
}

int test_free_slots_gate_apply() {
    DrumMatchModel m(drum_config(0));
    make_ready(m);
    run_to(m, fake_drum_outcome());
    CHECK(m.state() == DrumState::NoFreeSlot && m.view().held);
    CHECK_EQ_STR(m.view().status, "No free insert slot on this track. Free one, then Apply.");
    CHECK(!m.view().enabled.apply && !m.view().enabled.apply_native && m.view().enabled.cancel);

    DrumMatchModel n(drum_config(2));  // room for the plugin, not for six natives
    make_ready(n);
    run_to(n, fake_drum_outcome());
    CHECK(n.state() == DrumState::Matched && n.view().enabled.apply && !n.view().enabled.apply_native);
    CHECK_EQ_STR(n.view().apply_note, "Needs 6 free insert slots; this track has 2.");
    n.set_free_slots(6);
    CHECK(n.view().enabled.apply_native && n.view().apply_note.empty());
    return 0;
}

int test_a_b_is_off_without_a_render_path_and_says_so() {
    DrumConfig c = drum_config();
    c.preview_available = false;
    DrumMatchModel m(c);
    make_ready(m);
    run_to(m, fake_drum_outcome());
    CHECK(!m.view().enabled.ab);
    CHECK_EQ_STR(m.view().ab_note,
                 "A/B is not available in this build: the processed hits cannot be rendered for listening yet.");
    m.set_ab("mine");
    CHECK(m.view().ab_choice == "reference");  // it never claims to play

    DrumMatchModel n(drum_config());
    make_ready(n);
    run_to(n, fake_drum_outcome());
    n.set_ab("native");
    CHECK(n.view().ab_choice == "native" && n.view().enabled.ab);
    n.set_preview_gain(true, -1.2);
    CHECK_EQ_STR(n.view().gain_text, "Matched to reference: -1.2 dB");
    n.set_preview_gain(true, 0.01);
    CHECK_EQ_STR(n.view().gain_text, "Matched to reference: +0.0 dB");
    return 0;
}

int test_a_new_session_of_the_window_starts_empty() {
    DrumMatchModel m(drum_config());
    make_ready(m);
    run_to(m, fake_drum_outcome());
    m.mark_applied();
    DrumMatchModel fresh(drum_config());
    CHECK(fresh.state() == DrumState::Empty && !fresh.has_result() && fresh.view().hits.empty());
    CHECK(fresh.view().ab_choice == "reference" && fresh.view().meters[0].readout == "not measured");
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_the_input_states();
    rc |= test_the_class_comes_from_the_name_and_the_operator_confirms();
    rc |= test_running_shows_phase_and_step_and_no_eta();
    rc |= test_matched_lists_the_features_and_the_pitch_as_a_residual();
    rc |= test_the_pitch_is_gated_like_any_row_only_with_voice();
    rc |= test_partly_matched_counts_what_is_beyond();
    rc |= test_the_snare_draws_ring_and_wires_not_sub();
    rc |= test_stopped_at_budget_and_not_reached();
    rc |= test_the_analyzers_refusals_have_their_own_words();
    rc |= test_stop_and_interruption();
    rc |= test_the_stem_model_is_chosen_never_silently_replaced();
    rc |= test_isolation_applies_to_a_mix_only_and_the_backend_is_named();
    rc |= test_the_case_segments_and_the_print();
    rc |= test_the_hit_strip_and_exclusion();
    rc |= test_a_build_with_no_hit_extractor_says_so();
    rc |= test_an_input_change_drops_the_result();
    rc |= test_the_request_carries_what_the_window_shows();
    rc |= test_edits_apply_and_the_slots();
    rc |= test_free_slots_gate_apply();
    rc |= test_a_b_is_off_without_a_render_path_and_says_so();
    rc |= test_a_new_session_of_the_window_starts_empty();
    if (rc == 0) std::printf("test_ui_tone_match_drum_states: all passed\n");
    return rc;
}
