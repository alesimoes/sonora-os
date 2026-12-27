// SPDX-License-Identifier: GPL-3.0-or-later
//
// The window's parts apart from its states: the chart bars and their
// tolerance band, the chain cards, the analyzer's argument list and progress
// line, Apply as one undo step on a real History, and the Bounce window's
// loudness ownership rule.
#include <cmath>

#include "master_test_support.h"
#include "sonora/model/history.h"
#include "sonora/model/insert_strips.h"
#include "sonora/ui_master_assistant/bounce_loudness.h"
#include "sonora/ui_master_assistant/master_apply.h"
#include "sonora/ui_master_assistant/master_format.h"

using namespace sonora::ui_master::test;
using sonora::analyze::MasterReport;
namespace model = sonora::model;

namespace {

int bars_carry_the_tolerance_band_and_the_unmeasured_gap() {
    analyze::MasterDiagnosis d = diagnosis(-12.0, -2.0, 0.0);
    d.deviation_db[0] = 3.1;   // 40 Hz, outside the core: tolerance 3.0
    d.deviation_db[5] = 1.6;   // 125 Hz, core: tolerance 1.5
    d.deviation_db[10] = 6.1;  // 400 Hz, beyond 6 dB
    d.band_valid[3] = false;   // 80 Hz not measurable
    const auto bars = band_bars(d, nullptr);
    CHECK(bars.size() == 27);
    CHECK(bars[0].tolerance_db == 3.0 && bars[5].tolerance_db == 1.5 && bars[23].tolerance_db == 1.5 &&
          bars[24].tolerance_db == 3.0);
    CHECK(bars[0].tone == Tone::Close && bars[5].tone == Tone::Close && bars[1].tone == Tone::Within);
    CHECK(bars[10].tone == Tone::Beyond && bars[10].fix_in_mix);
    CHECK(!bars[3].valid && bars[3].tone == Tone::None);  // an empty slot, never a zero bar
    CHECK_EQ_STR(bars[3].tip, "80 Hz: not measured");
    CHECK_EQ_STR(bars[0].tip, "40 Hz: 3.1 dB too much");
    CHECK_EQ_STR(worst_band_text(d), "Worst: 400 Hz, 6.1 dB too much");

    const analyze::MasterDiagnosis before = diagnosis(-18.0, -1.0, 2.0);
    const auto ghost = band_bars(d, &before);
    CHECK(ghost[1].has_before && ghost[1].before_db == 2.0);  // odd bands are +dev in the builder
    return 0;
}

int cards_summarise_the_steps_and_prune_the_rest() {
    MasterReport r = matched_report();
    auto cards = chain_cards(r.proposal, {}, false);
    CHECK(cards.size() == 4);
    CHECK_EQ_STR(cards[0].role, "Corrective EQ");
    CHECK_EQ_STR(cards[0].name, "AS EQ");
    CHECK(cards[0].lines.size() >= 2);
    CHECK_EQ_STR(cards[0].lines[0], "1 cut");
    CHECK_EQ_STR(cards[0].lines[1], "deepest -3.5 dB at 250 Hz");
    CHECK_EQ_STR(cards[1].lines[0], "3 bands");
    CHECK_EQ_STR(cards[1].lines[1], "ratio up to 1.8:1");
    CHECK_EQ_STR(cards[2].lines[0], "low width 30 %");
    CHECK_EQ_STR(cards[3].name, "AS Mastering Console");
    CHECK_EQ_STR(cards[3].lines[0], "gain +6.0 dB");
    CHECK_EQ_STR(cards[3].lines[1], "ceiling -2.0 dBTP");
    CHECK(cards[3].step == 3 && !cards[3].pruned);

    r.proposal.steps.erase(r.proposal.steps.begin() + 2);  // the imager
    cards = chain_cards(r.proposal, {edit_key(0, "bell1_gain")}, false);
    CHECK(cards[2].pruned && cards[2].step == -1);
    CHECK_EQ_STR(cards[2].pruned_text, "Not needed: width 100 %, nothing to narrow");
    CHECK(cards[0].edited && !cards[1].edited);
    CHECK(cards[3].step == 2);  // the console's index in the plan moved with the pruned step
    return 0;
}

int the_analyzer_gets_the_target_and_nothing_else() {
    MasterRequest r;
    r.mix_path = "/m/my mix.wav";
    r.target = analyze::destination_target(analyze::MasterDestination::Streaming);
    std::vector<std::string> want = {"master", "/m/my mix.wav", "--destination", "streaming", "--target-lufs",
                                     "-14.000", "--ceiling", "-1.000", "--out", "/tmp/r.json"};
    CHECK(master_args(r, "/tmp/r.json") == want);
    r.curve_path = "/refs/a b.wav";
    r.have_region = true;
    r.region_start_s = 12.0;
    r.region_end_s = 80.5;
    r.quick = true;
    want = {"master", "/m/my mix.wav", "--destination", "streaming", "--target-lufs", "-14.000", "--ceiling",
            "-1.000", "--curve", "/refs/a b.wav", "--region", "12.000:80.500", "--quick", "--out", "/tmp/r.json"};
    CHECK(master_args(r, "/tmp/r.json") == want);

    r.low_end = "more";
    const std::vector<std::string> args = master_args(r, "/tmp/r.json");
    CHECK(args[10] == "--low-end" && args[11] == "more");

    int e = 0, b = 0;
    CHECK(parse_progress_line("master: evaluation 132 of 300, best cost 4.20", e, b) && e == 132 && b == 300);
    CHECK(!parse_progress_line("master: evaluation 500 of 300", e, b));
    CHECK(!parse_progress_line("reading the mix", e, b));
    return 0;
}

int the_undo_step_is_named_by_the_target() {
    analyze::LoudnessTarget t = analyze::destination_target(analyze::MasterDestination::Sonora);
    CHECK_EQ_STR(target_label(t), "Sonora -12");
    t = analyze::destination_target(analyze::MasterDestination::Broadcast);
    CHECK_EQ_STR(target_label(t), "Broadcast -23");
    t = {analyze::MasterDestination::Custom, -13.5, -1.0};
    CHECK_EQ_STR(target_label(t), "Custom -13.5");
    CHECK(crest_limit_db(analyze::destination_target(analyze::MasterDestination::Sonora)) == 6.0);
    CHECK(crest_limit_db(analyze::destination_target(analyze::MasterDestination::Streaming)) == 4.0);
    return 0;
}

int cells_come_from_the_descriptors_and_skip_the_fixed_values() {
    Config c;
    c.describe = [](const std::string&, const std::string& id, ui_tone_match::CellParam& out) {
        if (id == "no_descriptor") return false;
        out.name = id;
        out.min = -12.0;
        out.max = 12.0;
        out.unit = "dB";
        return true;
    };
    MasterModel m(c);
    m.set_source(mix_file("mix.wav", 90.0));
    MasterReport r = matched_report();
    r.proposal.steps[0].params.push_back({"no_descriptor", 1.0});
    run_to(m, report_outcome(r));
    const auto eq = m.sections(0);
    // An eq's bells are a section each; the output sits in the unnamed one.
    CHECK(eq.size() == 2 && eq[0].name == "Bell 1" && eq[0].params.size() == 4);
    CHECK(eq[1].name.empty() && eq[1].params.size() == 1 && eq[1].params[0].key == "output");
    for (const auto& g : eq)
        for (const auto& p : g.params) CHECK(p.key != "no_descriptor");  // no descriptor, no control
    const auto console = m.sections(3);
    CHECK(console.size() == 1 && console[0].name.empty());
    for (const auto& p : console[0].params)
        CHECK(p.key != "ceiling" && p.key != "auto_level" && p.key != "target_lufs" && p.key != "comp_ratio");
    bool has_gain = false;
    for (const auto& p : console[0].params) has_gain = has_gain || (p.key == "gain" && p.value == 6.0);
    CHECK(has_gain);
    CHECK(m.sections(9).empty());
    return 0;
}

// --- Apply on a real History -------------------------------------------------

model::History fresh() {
    model::SessionSettings s;
    s.name = "master-assistant";
    return model::History{model::new_session(s)};
}

// A class A processor (20/50 us), so the fixture chain plus it stays inside the
// Master budget (ADR-0318 s9); the heavy case is its own test below.
model::AddInsert foreign(const model::Snapshot& at, std::uint8_t slot, const char* id = "utility",
                         const char* name = "AS Utility") {
    model::AddInsert op;
    op.track = model::kMasterOutput;
    op.insert = at.next_id;
    op.slot = slot;
    op.plugin = model::PluginRef{model::PluginFormat::Lv2, std::string("urn:sonora:native:") + id, name, "1"};
    return op;
}

int apply_is_one_undo_step_and_undo_is_exact() {
    model::History h = fresh();
    std::string err;
    CHECK(h.apply(model::Operation{foreign(h.current(), 0)}, err));
    const model::Snapshot before = h.current();

    ApplyPlan plan;
    CHECK(build_master_apply(matched_report(), before, plan, err));
    CHECK_EQ_STR(plan.compound.label, "Master Assistant: Sonora -12");
    CHECK(plan.compound.ops.size() == 4);
    CHECK(plan.notes.size() == 1);  // the foreign limiter was seen and left alone
    CHECK(h.apply(model::Operation{plan.compound}, err));
    const model::Snapshot& after = h.current();
    CHECK(after.edit->master_inserts.size() == 5);
    CHECK(after.edit->master_inserts[0].plugin.name == "AS Utility");  // foreign insert kept, first
    const analyze::LoudnessOwner owner =
        analyze::master_loudness_owner(after.edit->master_inserts, after.mix);
    CHECK(owner.owned && owner.target_lufs == -12.0 && owner.ceiling_dbtp == -2.0);

    CHECK(h.undo());  // one undo step takes the whole chain back
    CHECK(model::same_document(h.current(), before));
    CHECK(!analyze::master_loudness_owner(h.current().edit->master_inserts, h.current().mix).owned);
    return 0;
}

int a_heavy_foreign_insert_is_refused_over_the_master_budget() {
    model::History h = fresh();
    std::string err;
    CHECK(h.apply(model::Operation{foreign(h.current(), 0, "limiter", "AS Limiter")}, err));  // class C
    ApplyPlan plan;
    CHECK(!build_master_apply(matched_report(), h.current(), plan, err));  // 650 / 1350 us
    CHECK(err.find("over its budget of 600 and 1200 us") != std::string::npos);
    CHECK(err.find("remove or bypass AS Limiter") != std::string::npos);
    return 0;
}

int a_second_apply_replaces_the_first_chain_in_one_step() {
    model::History h = fresh();
    std::string err;
    ApplyPlan a;
    CHECK(build_master_apply(matched_report(), h.current(), a, err));
    CHECK(h.apply(model::Operation{a.compound}, err));
    const model::Snapshot first = h.current();
    CHECK(first.edit->master_inserts.size() == 4);

    MasterReport streaming = matched_report();
    streaming.target = analyze::destination_target(analyze::MasterDestination::Streaming);
    streaming.proposal.steps.back().params.back().value = 1.0;  // any change of a value
    ApplyPlan b;
    CHECK(build_master_apply(streaming, h.current(), b, err));
    CHECK_EQ_STR(b.compound.label, "Master Assistant: Streaming -14");
    CHECK(h.apply(model::Operation{b.compound}, err));
    CHECK(h.current().edit->master_inserts.size() == 4);  // replaced, not stacked
    CHECK(h.undo());
    CHECK(model::same_document(h.current(), first));
    return 0;
}

int fix_in_the_mix_applies_nothing() {
    model::History h = fresh();
    MasterReport r = matched_report();
    r.fix_in_mix = true;
    r.fix_in_mix_reason = "band 250 Hz is more than 6 dB off";
    ApplyPlan plan;
    std::string why;
    CHECK(!build_master_apply(r, h.current(), plan, why));
    CHECK(why.find("fix in the mix") != std::string::npos);
    CHECK(plan.compound.ops.empty());
    CHECK(h.current().edit->master_inserts.empty());
    CHECK(master_plugin_uris(matched_report()).front() == "urn:sonora:native:eq");
    return 0;
}

// --- Bounce loudness ownership -------------------------------------------------

int without_a_chain_the_bounce_is_today() {
    const BounceLoudnessView v = bounce_loudness_view(analyze::LoudnessOwner{}, false, -12.0, std::nullopt);
    CHECK(!v.owned && v.normalise_default && v.line.empty() && !v.warn);
    // Override has no meaning without an owner: nothing is shown.
    const BounceLoudnessView o = bounce_loudness_view(analyze::LoudnessOwner{}, true, -12.0, -12.3);
    CHECK(!o.owned && o.sum_line.empty() && !o.warn);
    return 0;
}

int an_owned_loudness_opens_normalise_off_with_its_line() {
    analyze::LoudnessOwner owner;
    owner.owned = true;
    owner.target_lufs = -12.0;
    owner.ceiling_dbtp = -2.0;
    const BounceLoudnessView v = bounce_loudness_view(owner, false, -12.0, -12.1);
    CHECK(v.owned && !v.normalise_default && !v.override_on);
    CHECK_EQ_STR(v.line, "Loudness set by the master chain (target -12 LUFS, -2 dBTP).");
    CHECK(v.sum_line.empty() && !v.warn);
    return 0;
}

int override_shows_the_sum_and_warns_only_on_added_gain() {
    analyze::LoudnessOwner owner;
    owner.owned = true;
    owner.target_lufs = -12.0;
    owner.ceiling_dbtp = -2.0;
    BounceLoudnessView v = bounce_loudness_view(owner, true, -10.0, -11.8);
    CHECK(v.override_on && v.has_gain && std::fabs(v.gain_db - 1.8) < 1e-9);
    CHECK_EQ_STR(v.sum_line, "Chain -11.8 LUFS  +  override +1.8 dB  =  bounce -10.0 LUFS");
    CHECK(v.warn);
    CHECK_EQ_STR(v.warn_line,
                 "Peaks may exceed the chain's -2.0 dBTP ceiling: the bounce caps sample peaks at -1 dBFS only.");

    v = bounce_loudness_view(owner, true, -14.0, -11.8);  // a turn-down is not a warning
    CHECK(!v.warn && v.warn_line.empty() && v.gain_db < 0.0);

    v = bounce_loudness_view(owner, true, -12.0, std::nullopt);  // no report yet
    CHECK_EQ_STR(v.sum_line, "Run Master Assistant to see the gain the override adds.");
    CHECK(!v.has_gain && v.warn);  // the sign is unknown, so the warning stays
    CHECK_EQ_STR(owner_lost_notice(), "The master chain no longer owns loudness: Normalise is on again.");
    return 0;
}

int the_session_decides_who_owns_loudness() {
    model::History h = fresh();
    std::string err;
    ApplyPlan plan;
    CHECK(build_master_apply(matched_report(), h.current(), plan, err));
    CHECK(h.apply(model::Operation{plan.compound}, err));
    auto owner = [&] { return analyze::master_loudness_owner(h.current().edit->master_inserts, h.current().mix); };
    CHECK(owner().owned);
    // Something placed after the console: it is no longer the last stage.
    CHECK(h.apply(model::Operation{foreign(h.current(), 9)}, err));
    CHECK(!owner().owned);
    const BounceLoudnessView v = bounce_loudness_view(owner(), false, -12.0, std::nullopt);
    CHECK(!v.owned && v.normalise_default);  // today's block again
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += bars_carry_the_tolerance_band_and_the_unmeasured_gap();
    failed += cards_summarise_the_steps_and_prune_the_rest();
    failed += the_analyzer_gets_the_target_and_nothing_else();
    failed += the_undo_step_is_named_by_the_target();
    failed += cells_come_from_the_descriptors_and_skip_the_fixed_values();
    failed += apply_is_one_undo_step_and_undo_is_exact();
    failed += a_heavy_foreign_insert_is_refused_over_the_master_budget();
    failed += a_second_apply_replaces_the_first_chain_in_one_step();
    failed += fix_in_the_mix_applies_nothing();
    failed += without_a_chain_the_bounce_is_today();
    failed += an_owned_loudness_opens_normalise_off_with_its_line();
    failed += override_shows_the_sum_and_warns_only_on_added_gain();
    failed += the_session_decides_who_owns_loudness();
    if (failed == 0) std::puts("test_ui_master_assistant_parts: all passed");
    return failed == 0 ? 0 : 1;
}
