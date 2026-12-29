// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pieces under the window: the five meters (worst row, fill, units),
// the chain cards and parameter cells, the A/B loudness text, and Apply as
// one undoable Compound over a real model::History.
#include <cmath>

#include "sonora/model/history.h"
#include "sonora/ui_tone_match/tone_match_apply.h"
#include "sonora/ui_tone_match/tone_match_meters.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
using namespace sonora::ui_tone_match::test;
namespace analyze = sonora::analyze;
namespace model = sonora::model;

namespace {

int test_meter_takes_its_worst_row() {
    std::vector<analyze::FeatureResidual> res = {
        make_residual("harmonics", "levels_db", 4.1, 3.0),         // amber, 1.37x
        make_residual("harmonics", "odd_even_db", 1.0, 2.0),       // green
        make_residual("harmonics", "slope_db_per_10db", 7.0, 2.0, "residual beyond reach of the chain"),
    };
    const auto meters = build_meters(res, false, false);
    CHECK(meters.size() == 5);
    const MeterView& d = meters[2];
    CHECK_EQ_STR(d.name, "Distortion");
    CHECK(d.tone == Tone::Beyond);
    CHECK_EQ_STR(d.word, "BEYOND");
    CHECK_EQ_STR(d.readout, "7.0 dB per 10 dB");
    CHECK_EQ_STR(d.note, "residual beyond reach of the chain");
    CHECK(d.fill == 1.0);  // 3.5x, capped at 2x the tolerance
    CHECK(d.rows.size() == 3);
    CHECK(d.rows[0].tone == Tone::Close && d.rows[1].tone == Tone::Within);
    CHECK_EQ_STR(d.rows[0].label, "Harmonics H2 to H7 (max)");
    CHECK_EQ_STR(d.rows[0].tolerance, "3.0 dB");
    return 0;
}

int test_meter_fill_and_units() {
    std::vector<analyze::FeatureResidual> res = {
        make_residual("spectrum", "fine_db", 0.9, 1.5),
        make_residual("timbre", "mfcc", 1.1, 2.0),
        make_residual("dynamics", "decay_ms", 0.12, 0.2),
        make_residual("fizz", "flatness", 0.03, 0.05),
    };
    const auto m = build_meters(res, true, false);
    CHECK_EQ_STR(m[0].readout, "0.9 dB");
    CHECK(std::fabs(m[0].fill - 0.9 / 3.0) < 1e-9);  // distance / (2 x tolerance)
    CHECK_EQ_STR(m[1].name, "Cab");
    CHECK_EQ_STR(m[1].readout, "1.1");
    CHECK_EQ_STR(m[3].readout, "12 %");  // a relative decay, shown as a percentage
    CHECK_EQ_STR(m[4].readout, "0.03");
    CHECK(m[0].best_so_far && m[0].tone == Tone::Within && m[0].word == "WITHIN");
    CHECK(m[2].tone == Tone::None && m[2].readout == "not measured" && m[2].fill == 0.0);
    return 0;
}

int test_non_finite_distance_is_beyond() {
    auto r = make_residual("spectrum", "fine_db", 0.5, 1.5);
    r.distance = std::nan("");
    r.verdict = analyze::Verdict::Red;
    const auto m = build_meters({r}, false, false);
    CHECK(m[0].tone == Tone::Beyond && m[0].fill == 1.0);
    CHECK(m[0].readout == "n/a");  // never a made-up number
    return 0;
}

int test_cards_for_a_full_chain() {
    const auto p = guitar_proposal(true);
    const auto cards = build_cards(p, true, {}, nullptr);
    CHECK(cards.size() == 5);
    CHECK_EQ_STR(cards[0].role, "Pre EQ");
    CHECK_EQ_STR(cards[1].role, "Saturator");
    CHECK_EQ_STR(cards[2].role, "Amp");
    CHECK_EQ_STR(cards[3].role, "Cab");
    CHECK_EQ_STR(cards[4].role, "Post EQ");
    CHECK_EQ_STR(cards[1].readout1, "Drive 18.0 dB");
    CHECK_EQ_STR(cards[1].readout2, "Shape warm");
    CHECK_EQ_STR(cards[2].name, "capture-a");  // verbatim
    CHECK_EQ_STR(cards[2].readout1, "Input +3.0 dB");
    CHECK_EQ_STR(cards[3].name, "ir-a");
    // The two bells that move the sound most, largest |gain| first.
    CHECK_EQ_STR(cards[0].readout1, "250 Hz  +2.0 dB");
    CHECK_EQ_STR(cards[0].readout2, "3200 Hz  -1.0 dB");
    CHECK_EQ_STR(cards[4].readout1, "250 Hz  -3.5 dB");
    return 0;
}

int test_nc_tag_only_for_a_nc_capture() {
    const auto p = guitar_proposal(true);
    NcProbe nc = [](const std::string& kind, const std::string& id) { return kind == "capture" && id == "capture-a"; };
    auto cards = build_cards(p, true, {}, nc);
    CHECK(cards[2].nc_tag && !cards[1].nc_tag && !cards[3].nc_tag);
    cards = build_cards(p, true, {}, nullptr);  // no manifest says so: no tag
    for (const auto& c : cards) CHECK(!c.nc_tag);
    return 0;
}

int test_ghost_amp_card() {
    const auto cards = build_cards(guitar_proposal(false), false, {}, nullptr);
    CHECK(cards.size() == 4);
    CHECK(cards[2].ghost && cards[2].step == -1);
    CHECK_EQ_STR(cards[2].ghost_text, "no captures installed");
    CHECK(!cards[3].ghost && cards[3].step == 2);
    return 0;
}

int test_sections_and_cells() {
    const auto prof = analyze::guitar_profile();
    const auto p = guitar_proposal(true);
    const auto eq = build_sections(p, 0, prof);
    CHECK(eq.size() == 2);  // one section per bell
    CHECK_EQ_STR(eq[0].name, "Bell 1");
    CHECK(eq[0].params.size() == 2);
    CHECK_EQ_STR(eq[0].params[0].key, "bell1_freq");
    CHECK(eq[0].params[0].log && eq[0].params[0].unit == "Hz");

    const auto sat = build_sections(p, 1, prof);
    CHECK(sat.size() == 1 && sat[0].name.empty() && sat[0].params.size() == 5);
    const CellParam& shape = sat[0].params[1];
    CHECK(shape.choices == 3 && shape.labels.size() == 3);
    CHECK_EQ_STR(format_param(shape, 1.0), "warm");
    CHECK_EQ_STR(format_param(sat[0].params[0], 18.0), "18.0 dB");
    CHECK_EQ_STR(format_param(sat[0].params[3], 2400.0), "2400 Hz");
    CHECK(build_sections(p, 99, prof).empty());
    return 0;
}

int test_position_round_trip() {
    CellParam f;
    f.min = 500.0;
    f.max = 8000.0;
    f.log = true;
    CHECK(std::fabs(param_value_at(f, param_position(f, 2000.0)) - 2000.0) < 1e-6);
    CHECK(param_position(f, 100.0) == 0.0 && param_position(f, 1e6) == 1.0);
    CellParam shape;
    shape.min = 0.0;
    shape.max = 2.0;
    shape.choices = 3;
    CHECK(param_value_at(shape, 0.4) == 1.0);  // snaps to a whole step
    return 0;
}

int test_gain_text() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), true)));
    CHECK(m.view().gain_text.empty());  // nothing is measured yet: no number
    PreviewLoudness p;
    p.ok = true;
    p.reference_lufs = -18.0;
    p.mine_lufs = -19.2;  // Mine is quieter: it is raised
    m.set_preview(p);
    CHECK_EQ_STR(m.view().gain_text, "Matched to reference: +1.2 dB");
    p.mine_lufs = -16.8;  // Mine is louder: the reference is raised
    m.set_preview(p);
    CHECK_EQ_STR(m.view().gain_text, "Matched to reference: -1.2 dB (reference raised by 1.2 dB)");
    p.mine_lufs = -18.0;
    m.set_preview(p);
    CHECK_EQ_STR(m.view().gain_text, "Matched to reference: +0.0 dB");
    return 0;
}

int test_ab_needs_a_render_path() {
    Config c = config();
    c.preview_available = false;
    ToneMatchModel m(c);
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), true)));
    const View v = m.view();
    CHECK(!v.enabled.ab);  // a toggle that switches nothing would lie
    CHECK(!v.ab_note.empty());
    m.set_ab_mine(true);
    CHECK(!m.view().ab_mine);
    return 0;
}

// ---- Apply ------------------------------------------------------------

struct FakeResolver final : PluginResolver {
    bool resolve(const std::string& id, ResolvedPlugin& out, std::string& why) override {
        if (id == "amp" && !has_amp) {
            why = "The amp plugin is not installed here.";
            return false;
        }
        out.ref.format = model::PluginFormat::Lv2;
        out.ref.id = "urn:sonora:native:" + id;
        out.ref.name = id;
        out.param_keys = {"drive", "shape", "mode", "focus", "tone", "input",
                          "bell1_freq", "bell1_gain", "bell2_freq", "bell2_gain",
                          "head_on", "cab_box"};  // the cabinet step is the amp's
        return true;
    }
    bool has_amp = true;
};

struct Session {
    model::History h;
    model::Id track = 0;
    model::Id next = 0;
    Session() : h(model::new_session(make_settings())) {
        model::AddTrack t;
        t.track = h.current().next_id;
        t.playlist = t.track + 1;
        t.name = "Guitar";
        t.playlist_name = "Guitar.01";
        t.mix.input = {0};
        std::string err;
        if (!h.apply(t, err)) std::fprintf(stderr, "setup: %s\n", err.c_str());
        track = t.track;
        next = h.current().next_id;
    }
    static model::SessionSettings make_settings() {
        model::SessionSettings s;
        s.name = "Test";
        return s;
    }
    std::function<model::Id()> ids() {
        return [this] { return next++; };
    }
    const std::vector<model::Insert>& inserts() const { return h.current().edit->tracks[0]->inserts; }
};

int test_apply_is_one_undo_step() {
    Session s;
    FakeResolver r;
    ApplyPlan plan;
    std::string why;
    const std::vector<model::Insert> before = s.inserts();
    CHECK(build_apply_plan(guitar_proposal(true), r, s.track, {0, 1, 2, 3, 4, 5}, s.ids(), plan, why));
    CHECK_EQ_STR(plan.compound.label, "Tone Match: guitar");
    CHECK(plan.compound.ops.size() == 5);
    CHECK(s.h.apply(model::Operation(plan.compound), why));
    CHECK(s.inserts().size() == 5);
    CHECK_EQ_STR(s.inserts()[1].plugin.id, "urn:sonora:native:saturator");
    CHECK(s.inserts()[1].slot == 1);
    // The values are the proposal's, visible and ordinary.
    const model::InsertMix* im = s.h.current().mix.find_insert(s.inserts()[1].id);
    CHECK(im != nullptr);
    bool drive = false;
    for (const auto& p : im->params) drive = drive || (p.key == "drive" && p.value == 18.0f);
    CHECK(drive);
    // One Undo removes the whole chain.
    CHECK(s.h.undo());
    CHECK(s.inserts() == before);  // the strip is as it was
    CHECK(s.h.redo() && s.inserts().size() == 5);  // and Redo brings all of it back
    return 0;
}

int test_apply_refuses_whole_when_a_slot_is_missing() {
    Session s;
    FakeResolver r;
    ApplyPlan plan;
    std::string why;
    CHECK(!build_apply_plan(guitar_proposal(true), r, s.track, {0, 1}, s.ids(), plan, why));
    CHECK_EQ_STR(why, "Needs 5 free insert slots; this track has 2.");
    return 0;
}

int test_apply_refuses_what_it_cannot_write() {
    Session s;
    FakeResolver r;
    ApplyPlan plan;
    std::string why;
    r.has_amp = false;
    CHECK(!build_apply_plan(guitar_proposal(true), r, s.track, {0, 1, 2, 3, 4}, s.ids(), plan, why));
    CHECK_EQ_STR(why, "The amp plugin is not installed here.");
    r.has_amp = true;
    auto p = guitar_proposal(false);
    p.steps[1].params.push_back({"warp", 1.0});
    CHECK(!build_apply_plan(p, r, s.track, {0, 1, 2}, s.ids(), plan, why));
    CHECK(why.find("no parameter 'warp'") != std::string::npos);
    p = guitar_proposal(false);
    p.steps[1].target = analyze::StepTarget::NewAux;
    CHECK(!build_apply_plan(p, r, s.track, {0, 1, 2}, s.ids(), plan, why));
    CHECK(!build_apply_plan({}, r, s.track, {0}, s.ids(), plan, why));
    return 0;
}

int test_apply_says_what_it_does_not_load() {
    Session s;
    FakeResolver r;
    ApplyPlan plan;
    std::string why;
    CHECK(build_apply_plan(guitar_proposal(true), r, s.track, {0, 1, 2, 3, 4}, s.ids(), plan, why));
    CHECK(plan.notes.size() == 2);
    CHECK(plan.notes[0].find("capture-a") != std::string::npos);
    CHECK(plan.notes[1].find("ir-a") != std::string::npos);
    return 0;
}

int test_apply_writes_the_edited_values() {
    ToneMatchModel m(config());
    make_ready(m);
    run_to(m, report_outcome(make_report(guitar_residuals(0.5), false)));
    CHECK(m.edit_param(1, "drive", 30.0));
    Session s;
    FakeResolver r;
    ApplyPlan plan;
    std::string why;
    CHECK(build_apply_plan(m.proposal(), r, s.track, {0, 1, 2}, s.ids(), plan, why));
    const auto* add = plan.compound.ops[1].get_if<model::AddInsert>();
    CHECK(add != nullptr);
    bool drive = false;
    for (const auto& p : add->params) drive = drive || (p.key == "drive" && p.value == 30.0f);
    CHECK(drive);  // the value on screen, not the search's
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_meter_takes_its_worst_row();
    rc |= test_meter_fill_and_units();
    rc |= test_non_finite_distance_is_beyond();
    rc |= test_cards_for_a_full_chain();
    rc |= test_nc_tag_only_for_a_nc_capture();
    rc |= test_ghost_amp_card();
    rc |= test_sections_and_cells();
    rc |= test_position_round_trip();
    rc |= test_gain_text();
    rc |= test_ab_needs_a_render_path();
    rc |= test_apply_is_one_undo_step();
    rc |= test_apply_refuses_whole_when_a_slot_is_missing();
    rc |= test_apply_refuses_what_it_cannot_write();
    rc |= test_apply_says_what_it_does_not_load();
    rc |= test_apply_writes_the_edited_values();
    if (!rc) std::puts("ui_tone_match parts: ok");
    return rc;
}
