// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pieces under the Tone Match Drum window: the feature groups and their
// verdicts (and the pitch residual), the stage cards and cells, the reserved
// Voice card, and Apply as one undoable Compound over a real model::History,
// for the plugin and for the native chain.
#include <algorithm>

#include "sonora/model/history.h"
#include "sonora/ui_tone_match/drum_apply.h"
#include "sonora/ui_tone_match/drum_fakes.h"
#include "sonora/ui_tone_match/drum_report_rows.h"
#include "sonora/ui_tone_match/drum_stages.h"
#include "tone_match_test_support.h"

using namespace sonora::ui_tone_match;
namespace analyze = sonora::analyze;
namespace td = sonora::tonematch_drum;
namespace model = sonora::model;
using analyze::FeatureRow;

namespace {

int test_a_group_shows_its_worst_row() {
    const std::vector<FeatureRow> rows = {
        {"attack_rise", "ms", 0.3f, 0.5f, true, ""},
        {"attack_prominence", "dB", 1.4f, 1.0f, false, "Transient is softer than the reference."},
        {"saturation_crest", "dB", 3.0f, 1.0f, false, "Crest beyond reach."},
    };
    const DrumMeters m = build_drum_meters(rows, analyze::InstrumentClass::Kick, false, false, false);
    const DrumMeterView& attack = m.groups[0];
    CHECK_EQ_STR(attack.name, "Attack");
    CHECK(attack.tone == Tone::Close && attack.word == "CLOSE");  // 1.4 <= 2 x 1.0
    CHECK_EQ_STR(attack.readout, "1.4 dB");
    CHECK_EQ_STR(attack.note, "Transient is softer than the reference.");
    CHECK(attack.rows.size() == 2 && attack.rows[0].tone == Tone::Within);
    CHECK(attack.fill > 0.69 && attack.fill < 0.71);  // 1.4 / (2 x 1.0)
    const DrumMeterView& sat = m.groups[6];
    CHECK_EQ_STR(sat.id, "saturation");
    CHECK(sat.tone == Tone::Beyond && sat.fill == 1.0);
    CHECK(m.groups[1].tone == Tone::None && m.groups[1].readout == "not measured");  // never a zero
    CHECK(count_drum_not_within(m.groups) == 2);
    return 0;
}

int test_the_body_pitch_is_a_residual_unless_voice_took_part() {
    const std::vector<FeatureRow> rows = {{"body_f0", "%", 17.0f, 0.0f, false, ""}};
    DrumMeters m = build_drum_meters(rows, analyze::InstrumentClass::Kick, false, false, false);
    CHECK(m.has_pitch && m.pitch.residual && m.pitch.word == "RESIDUAL" && m.pitch.tone == Tone::None);
    CHECK_EQ_STR(m.pitch.note, "Only the Voice stage can reach it.");  // the default sentence
    CHECK(m.pitch.fill == 0.0);                                         // no meter bar
    CHECK(count_drum_not_within(m.groups) == 0);                       // not a failure the knobs can fix
    for (const auto& g : m.groups) CHECK(g.id != "body_f0");           // its own row, not in Body

    const std::vector<FeatureRow> gated = {{"body_f0", "%", 4.0f, 3.0f, false, "Voice reached 4 %."}};
    m = build_drum_meters(gated, analyze::InstrumentClass::Kick, true, false, false);
    CHECK(!m.pitch.residual && m.pitch.tone == Tone::Close && m.pitch.word == "CLOSE");
    return 0;
}

int test_unknown_rows_get_a_group_of_their_own_and_are_never_dropped() {
    const std::vector<FeatureRow> rows = {{"room_bleed", "dB", 6.0f, 3.0f, false, "Room bleed."}};
    const DrumMeters m = build_drum_meters(rows, analyze::InstrumentClass::Snare, false, false, false);
    CHECK(m.groups.size() == 8 && m.groups.back().id == "room_bleed");
    CHECK_EQ_STR(m.groups.back().name, "Room bleed");
    CHECK(m.groups.back().tone == Tone::Close);
    CHECK_EQ_STR(drum_row_label("wires_flatness"), "Wires flatness");
    CHECK(drum_group_id("wires_level") == "click_wires" && drum_group_id("hit_spectrum") == "spectrum");
    return 0;
}

int test_tier_words() {
    analyze::TonematchDrumReport r = analyze::fakes::fake_drum_report();
    CHECK_EQ_STR(drum_tier_text(r), "Matched (S)");
    r.fit.mode = sonora::tonematch::Mode::Capture;
    r.fit.tier = sonora::tonematch::Tier::Exact;
    CHECK_EQ_STR(drum_tier_text(r), "Exact capture (C)");
    r.fit.mode = sonora::tonematch::Mode::Mix;
    r.fit.tier = sonora::tonematch::Tier::Approximate;
    CHECK_EQ_STR(drum_tier_text(r), "Approximate (M)");
    r.fit.tier = sonora::tonematch::Tier::NotReached;
    CHECK_EQ_STR(drum_tier_text(r), "Not reached");
    return 0;
}

int test_shape_cards_follow_the_state() {
    const td::PluginState st = td::fakes::fake_state();
    const auto cards = build_shape_cards(st, {});
    CHECK(cards.size() == kShapeCardCount);
    CHECK_EQ_STR(cards[0].role, "Gate");
    CHECK(cards[0].ghost && cards[0].ghost_text == "No change");  // the gate is at its default
    CHECK_EQ_STR(cards[1].role, "Transient");
    CHECK(!cards[1].ghost && cards[1].readout1 == "Attack +4.5 dB" && cards[1].readout2 == "Sustain +0.0 dB");
    CHECK_EQ_STR(cards[2].readout1, "Threshold +0.0 dB");
    CHECK(cards[2].readout2 == "Ratio 4.0:1");
    CHECK_EQ_STR(cards[3].role, "EQ");
    CHECK(cards[3].readout1 == "60 Hz" && cards[3].readout2 == "+3.0 dB");  // the band with the largest gain
    CHECK(cards[4].ghost);  // no saturator drive
    const auto edited = build_shape_cards(st, {"comp_ratio"});
    CHECK(edited[2].edited && !edited[1].edited);
    td::PluginState gate = st;
    gate.params[static_cast<std::size_t>(td::Param::GateThresholdDb)] = -40.0f;
    CHECK_EQ_STR(build_shape_cards(gate, {})[0].readout1, "Threshold -40.0 dB");
    CHECK_EQ_STR(build_shape_cards(st, {})[0].readout1, "Threshold off");
    return 0;
}

int test_the_timbre_card() {
    const td::PluginState st = td::fakes::fake_state();
    DrumStageCardView c = build_timbre_card(&st, false);
    CHECK_EQ_STR(c.role, "TIMBRE (neural)");
    CHECK_EQ_STR(c.name, "Feather WaveNet");
    CHECK(c.readout1 == "Amount 100 %" && c.readout2 == "Eco off" && !c.ghost && !c.nc_tag);
    td::PluginState eco = st;
    eco.params[static_cast<std::size_t>(td::Param::TimbreVariant)] = 3.0f;
    CHECK_EQ_STR(build_timbre_card(&eco, true).readout2, "Eco on");
    CHECK(build_timbre_card(&eco, true).nc_tag);
    c = build_timbre_card(nullptr, false);
    CHECK(c.ghost && c.name == "not fitted" && c.ghost_text == "Not fitted: Shape only.");
    td::PluginState none = st;
    none.has_timbre = false;
    CHECK(build_timbre_card(&none, false).ghost);
    return 0;
}

int test_the_voice_card_is_reserved_disabled_and_unfocusable() {
    const DrumStageCardView v = build_voice_card();
    CHECK_EQ_STR(v.role, "VOICE");
    CHECK_EQ_STR(v.name, "reserved");
    CHECK_EQ_STR(v.readout1, "pending owner decision");
    CHECK_EQ_STR(v.readout2, "Shape and Timbre do not depend on it.");
    CHECK(v.disabled && !v.focusable && v.ghost);
    CHECK(v.tooltip.find("not a replacement") != std::string::npos);
    CHECK(v.tooltip.find("owner's decision") != std::string::npos);
    return 0;
}

int test_shape_cells_use_the_plugins_ranges() {
    const td::PluginState st = td::fakes::fake_state();
    const auto comp = build_shape_cells(st, 2);
    CHECK(comp.size() == 1 && comp[0].params.size() == 4);
    const CellParam& ratio = comp[0].params[1];
    CHECK(ratio.key == "comp_ratio" && ratio.min == 1.0 && ratio.max == 20.0 && ratio.log && ratio.value == 4.0);
    CHECK_EQ_STR(format_drum_param("comp_ratio", 4.0), "4.0:1");
    CHECK_EQ_STR(format_drum_param("eq1_freq_hz", 3200.0), "3.2 kHz");
    CHECK_EQ_STR(format_drum_param("gate_release_ms", 120.0), "120 ms");
    const auto eq = build_shape_cells(st, 3);
    CHECK(eq.size() == 4 && eq[0].name == "Bell 1" && eq[0].params.size() == 2);  // four bells, two cells each
    CHECK(build_shape_cells(st, 9).empty());
    for (std::size_t c = 0; c < kShapeCardCount; ++c)
        for (const auto& id : shape_card_param_ids(c))
            CHECK(id.rfind("voice", 0) != 0);  // Voice is never a Shape cell
    return 0;
}

// ---- Apply --------------------------------------------------------------

struct FakeResolver final : PluginResolver {
    bool resolve(const std::string& id, ResolvedPlugin& out, std::string& why) override {
        if (id == kDrumPluginId && !has_drum) {
            why = "The Tone Match Drum plugin is not installed here; nothing was applied.";
            return false;
        }
        out.ref.format = model::PluginFormat::Lv2;
        out.ref.id = "urn:sonora:native:" + id;
        out.ref.name = id;
        for (const auto& s : td::param_specs()) {
            if (drop == s.id) continue;
            out.param_keys.push_back(s.id);
        }
        out.param_keys.insert(out.param_keys.end(), {"threshold", "release", "attack", "sustain", "ratio", "drive",
                                                     "bell1_freq", "bell1_gain"});
        return true;
    }
    bool has_drum = true;
    std::string drop;  // a parameter the plugin lacks
};

struct Session {
    model::History h;
    model::Id track = 0;
    model::Id next = 0;
    Session() : h(model::new_session(make_settings())) {
        model::AddTrack t;
        t.track = h.current().next_id;
        t.playlist = t.track + 1;
        t.name = "Kick";
        t.playlist_name = "Kick.01";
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

int test_apply_is_one_insert_and_one_undo_step() {
    Session s;
    FakeResolver r;
    ApplyPlan plan;
    std::string why;
    const std::vector<model::Insert> before = s.inserts();
    td::PluginState st = td::fakes::fake_state();
    st.params[static_cast<std::size_t>(td::Param::CompRatio)] = 6.0f;  // an edit: the value on screen
    CHECK(build_drum_apply_plan(st, r, s.track, {3, 4}, s.ids(), plan, why));
    CHECK_EQ_STR(plan.compound.label, "Tone Match Drum: kick");
    CHECK(plan.compound.ops.size() == 1);
    CHECK(s.h.apply(model::Operation(plan.compound), why));
    CHECK(s.inserts().size() == 1 && s.inserts()[0].slot == 3);  // the first free slot
    CHECK_EQ_STR(s.inserts()[0].plugin.id, "urn:sonora:native:tonematch_drum");
    const model::InsertMix* im = s.h.current().mix.find_insert(s.inserts()[0].id);
    CHECK(im != nullptr);
    bool ratio = false, blend = false;
    for (const auto& p : im->params) {
        ratio = ratio || (p.key == "comp_ratio" && p.value == 6.0f);
        blend = blend || p.key == "voice_blend";
    }
    CHECK(ratio);
    CHECK(!blend);  // Voice is reserved: its blend is never written
    CHECK(plan.notes.size() == 1 && plan.notes[0].find("Timbre") != std::string::npos);
    CHECK(s.h.undo());
    CHECK(s.inserts() == before);  // the strip is as it was
    CHECK(s.h.redo() && s.inserts().size() == 1);

    st.cls = td::DrumClass::Snare;
    Session t;
    CHECK(build_drum_apply_plan(st, r, t.track, {0}, t.ids(), plan, why));
    CHECK_EQ_STR(plan.compound.label, "Tone Match Drum: snare");
    return 0;
}

int test_apply_refuses_whole_and_says_why() {
    Session s;
    FakeResolver r;
    ApplyPlan plan;
    std::string why;
    const td::PluginState st = td::fakes::fake_state();
    CHECK(!build_drum_apply_plan(st, r, s.track, {}, s.ids(), plan, why));
    CHECK_EQ_STR(why, "No free insert slot on this track. Free one, then Apply.");
    r.has_drum = false;
    CHECK(!build_drum_apply_plan(st, r, s.track, {0}, s.ids(), plan, why));
    CHECK_EQ_STR(why, "The Tone Match Drum plugin is not installed here; nothing was applied.");
    r.has_drum = true;
    r.drop = "sat_drive_db";
    CHECK(!build_drum_apply_plan(st, r, s.track, {0}, s.ids(), plan, why));
    CHECK(why.find("no parameter 'sat_drive_db'") != std::string::npos);
    CHECK(s.inserts().empty());  // nothing half applied
    return 0;
}

int test_the_native_chain_is_six_inserts_and_one_undo_step() {
    Session s;
    FakeResolver r;
    ApplyPlan plan;
    std::string why;
    const analyze::ChainProposal chain = fake_native_drum_chain();
    CHECK(chain.steps.size() == kNativeChainSteps);
    CHECK(build_native_chain_plan(chain, td::DrumClass::Kick, r, s.track, {0, 1, 2, 3, 4, 5}, s.ids(), plan, why));
    CHECK_EQ_STR(plan.compound.label, "Tone Match Drum: kick (native chain)");
    CHECK(s.h.apply(model::Operation(plan.compound), why));
    CHECK(s.inserts().size() == 6);
    CHECK_EQ_STR(s.inserts()[0].plugin.id, "urn:sonora:native:gate");  // chain order: Gate first,
    CHECK_EQ_STR(s.inserts()[5].plugin.id, "urn:sonora:native:eq");    // EQ post last
    CHECK(s.h.undo() && s.inserts().empty());

    CHECK(!build_native_chain_plan(chain, td::DrumClass::Kick, r, s.track, {0, 1}, s.ids(), plan, why));
    CHECK_EQ_STR(why, "Needs 6 free insert slots; this track has 2.");
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= test_a_group_shows_its_worst_row();
    rc |= test_the_body_pitch_is_a_residual_unless_voice_took_part();
    rc |= test_unknown_rows_get_a_group_of_their_own_and_are_never_dropped();
    rc |= test_tier_words();
    rc |= test_shape_cards_follow_the_state();
    rc |= test_the_timbre_card();
    rc |= test_the_voice_card_is_reserved_disabled_and_unfocusable();
    rc |= test_shape_cells_use_the_plugins_ranges();
    rc |= test_apply_is_one_insert_and_one_undo_step();
    rc |= test_apply_refuses_whole_and_says_why();
    rc |= test_the_native_chain_is_six_inserts_and_one_undo_step();
    if (rc == 0) std::printf("test_ui_tone_match_drum_parts: all passed\n");
    return rc;
}
