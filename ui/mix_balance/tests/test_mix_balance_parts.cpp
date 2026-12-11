// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pieces under the window: the report's rows and chips, the parameter
// cells and their limits, the card list, and Apply as one undo step per scope.
#include "sonora/model/history.h"
#include "mix_balance_test_support.h"
#include "sonora/ui_mix_balance/mix_balance_cells.h"

using namespace sonora::ui_mix_balance;
using namespace sonora::ui_mix_balance::test;
namespace model = sonora::model;

namespace {

int test_band_rows_before_now_target_and_chip() {
    analyze::MixBalanceReport r = report();
    r.before.bus_spectrum.db = {0, 0, 8, 0, 0, 0, 0, 0};
    r.after.bus_spectrum.db = {0, 0, 5, 0, 0, 0, 0, 0};
    const auto rows = build_band_rows(r, config().target_table, analyze::MixLimits{}, analyze::MixTolerances{});
    CHECK(rows.size() == 8);
    CHECK_EQ_STR(rows[2].name, "150-400 Hz");
    CHECK_EQ_STR(rows[2].before, "+7.0");  // tilt removed: 8 minus the mean of 1
    CHECK_EQ_STR(rows[2].now, "+4.4");
    CHECK_EQ_STR(rows[2].target, "+0.0");
    CHECK_EQ_STR(rows[2].tol, "+-2.0");
    CHECK(rows[2].tone == Tone::Beyond);  // 4.4 dB against a 2 dB tolerance
    CHECK_EQ_STR(rows[2].chip, "BEYOND +4.4 dB");
    CHECK(rows[2].now_pos == 1.0);        // clamped at the +4 dB end of the bar
    CHECK(rows[0].tone == Tone::Within && rows[0].note.empty());
    return 0;
}

int test_chip_words_follow_the_analyzers_scale() {
    analyze::MixBalanceReport r = report();
    r.after.bus_spectrum.db = {0, 0, 3.4, 0, 0, 0, 0, 0};  // tilt-free 2.975: CLOSE
    CHECK(build_band_rows(r, config().target_table, {}, {})[2].tone == Tone::Close);
    r.after.bus_spectrum.db = {0, 0, 2.0, 0, 0, 0, 0, 0};  // 1.75: WITHIN
    CHECK(build_band_rows(r, config().target_table, {}, {})[2].tone == Tone::Within);
    return 0;
}

int test_no_target_is_not_a_zero() {
    analyze::MixBalanceReport r = report();
    const auto rows = build_band_rows(r, TargetLookup(), {}, {});
    CHECK_EQ_STR(rows[2].target, "-");
    CHECK(!rows[2].has_target && rows[2].tone == Tone::None && rows[2].chip.empty());
    CHECK_EQ_STR(rows[2].before, "+6.1");  // what was measured is still shown
    return 0;
}

int test_metric_rows() {
    analyze::MixBalanceReport r = report();
    r.proposal.residuals[1] = residual("masking", "3", 2.4, 0.5);
    const auto name = [](const std::string& id) { return id == "3" ? std::string("Pad") : id; };
    const auto rows = build_metric_rows(r, name, {}, {});
    CHECK(rows.size() == 4);
    CHECK_EQ_STR(rows[0].name, "Masking");
    CHECK_EQ_STR(rows[0].readout, "worst Pad");
    CHECK(rows[0].tone == Tone::Beyond && rows[0].fill == 1.0);
    CHECK_EQ_STR(rows[3].readout, "integrated 0.1 LU");
    CHECK_EQ_STR(rows[3].limit, "held +-0.5 LU");
    CHECK(rows[3].tone == Tone::Within);
    r.proposal.residuals.pop_back();  // a metric the report lacks is not a zero
    CHECK_EQ_STR(build_metric_rows(r, name, {}, {})[3].readout, "not measured");
    return 0;
}

int test_masking_pairs_sorted_and_leader_kept() {
    const analyze::MixBalanceReport r = report();
    const auto name = [](const std::string& id) { return id == "1" ? "Lead Vox" : id == "2" ? "Bass" : "Pad"; };
    std::size_t total = 0;
    auto rows = build_pair_rows(r, name, "1", 0, total);
    CHECK(total == 2 && rows.size() == 2);
    CHECK_EQ_STR(rows[0].names, "Bass masks Pad");  // the worst contested cell first
    CHECK_EQ_STR(rows[0].contested, "34 % to 12 %");
    CHECK(rows[0].tone == Tone::Within && !rows[0].leader_kept);  // cleared to the floor
    CHECK(rows[1].leader_kept && rows[1].tone == Tone::Beyond);   // it did not move
    CHECK(rows[0].band.find("kHz") != std::string::npos);
    rows = build_pair_rows(r, name, "", 1, total);
    CHECK(rows.size() == 1 && total == 2);
    return 0;
}

int test_limit_chips() {
    analyze::MixBalanceReport r = report();
    const auto chips = build_limit_chips(r.proposal, analyze::MixLimits{});
    CHECK(chips.size() == 4);
    CHECK_EQ_STR(chips[0].name, "GR 4 dB");
    CHECK_EQ_STR(chips[0].used, "-");  // the report carries no gain reduction
    CHECK_EQ_STR(chips[1].used, "3.0");
    CHECK(chips[1].at_limit && !chips[2].at_limit);
    CHECK_EQ_STR(chips[2].used, "2.0");  // the track's cut
    CHECK_EQ_STR(chips[3].used, "0.0");
    return 0;
}

int test_cells_are_clamped_at_the_limit() {
    const analyze::MixLimits lim;
    const analyze::ProposalStep s = eq_step({{"bell1_gain", -2.0}, {"bell1_freq", 220}, {"bell1_q", 1.4}, {"hpf_freq", 30}});
    const auto bus = build_step_sections(s, "bus", 0, true, lim);
    CHECK(bus.size() == 2 && bus[0].name == "Bell 1" && bus[1].name == "High-pass");
    CHECK(bus[0].params[0].min == -3.0 && bus[0].params[0].max == 3.0);  // the bus limit, not the descriptor's 24
    CHECK_EQ_STR(bus[0].params[0].key, "bus#0:bell1_gain");
    const auto track = build_step_sections(s, "7", 1, false, lim);
    CHECK(track[0].params[0].min == -6.0 && track[0].params[0].max == 3.0);
    CHECK(clamp_param("eq", "bell1_gain", true, lim, 9.0) == 3.0);
    CHECK(clamp_param("eq", "bell1_gain", false, lim, -9.0) == -6.0);
    CHECK(clamp_param("multiband", "b2_ratio", true, lim, 8.0) == 2.5);
    CHECK(clamp_param("multiband", "b2_makeup", true, lim, -9.0) == -4.0);
    analyze::ProposalStep mb;
    mb.plugin_id = "multiband";
    mb.params = {{"b1_ratio", 2.0}, {"b2_threshold", -30.0}, {"mystery", 1.0}};
    const auto sec = build_step_sections(mb, "bus", 1, true, lim);
    CHECK(sec.size() == 2 && sec[0].name == "Band 1" && sec[1].name == "Band 2");  // unknown ids are not drawn
    return 0;
}

int test_cell_keys_round_trip() {
    std::string strip, id;
    std::size_t step = 9;
    CHECK(split_cell_key(cell_key("42", 3, "bell2_gain"), strip, step, id));
    CHECK(strip == "42" && step == 3 && id == "bell2_gain");
    CHECK(!split_cell_key("bell2_gain", strip, step, id) && !split_cell_key("a#x:b", strip, step, id));
    return 0;
}

// The analyser heads a track's lines "Track <id>" and lists maskers by id;
// the card shows the reason with the session's names.
int test_reasons_from_the_analysers_own_lines() {
    analyze::MixBalanceReport r = report();
    r.proposal.diff = {"Bus: EQ -3.0 dB @ 220 Hz Q 1.4", "Track 2: high-pass 30 Hz",
                       "Track 2: EQ -2.0 dB @ 2800 Hz Q 1.20 - unmasks 3, 1"};
    MixBalanceModel m(config());
    run_to(m, outcome(r));
    const View v = m.view();
    CHECK(v.cards.size() == 2 && v.cards[1].name == "Bass");
    bool found = false;
    for (const auto& s : v.cards[1].steps) found = found || s.reason == "unmasks Pad, Lead Vox";
    CHECK(found);
    return 0;
}

int test_cards_in_mixer_order_with_reasons() {
    MixBalanceModel m(config());
    run_to(m, outcome(report()));
    const View v = m.view();
    CHECK(v.cards.size() == 2);
    CHECK(v.cards[0].key == "bus" && v.cards[0].label == "Bus");
    CHECK_EQ_STR(v.cards[0].steps_text, "1 step");
    CHECK_EQ_STR(v.cards[0].steps[0].reason, "less low-mid build-up");  // the analyzer's words
    CHECK_EQ_STR(v.cards[0].not_proposed, "Multiband not proposed: no measured gain above tolerance.");
    CHECK(v.cards[1].name == "Bass" && v.cards[1].steps[0].reason == "unmasks Pad");
    CHECK(v.cards[1].not_proposed.empty());  // a track says nothing about a multiband it never got
    CHECK_EQ_STR(v.pairs_title, "MASKING PAIRS  2 of 2 shown");
    return 0;
}

int test_cards_after_the_eighth_start_folded() {
    Config c = config();
    c.tracks.clear();
    analyze::MixBalanceReport r = report(false);
    for (int i = 1; i <= 10; ++i) {
        c.tracks.push_back({std::to_string(i), "T" + std::to_string(i)});
        analyze::TrackChain t;
        t.track_id = std::to_string(i);
        t.chain.steps.push_back(eq_step({{"bell1_gain", -1.0}, {"bell1_freq", 300}}));
        r.proposal.tracks.push_back(std::move(t));
    }
    MixBalanceModel m(c);
    run_to(m, outcome(r));
    View v = m.view();
    CHECK(v.cards.size() == 10 && !v.cards[7].folded && v.cards[8].folded && v.folded_more == 2);
    m.set_folded("9", false);
    CHECK(!m.view().cards[8].folded && m.view().folded_more == 1);
    return 0;
}

// ---- Apply ------------------------------------------------------------

struct Resolver final : PluginResolver {
    bool resolve(const std::string& id, ResolvedPlugin& out, std::string& why) override {
        if (id == "multiband" && !has_multiband) {
            why = "The multiband plugin is not installed here.";
            return false;
        }
        out.ref.format = model::PluginFormat::Lv2;
        out.ref.id = "urn:sonora:native:" + id;
        out.ref.name = id;
        out.param_keys = {"bell1_freq", "bell1_gain", "bell1_q", "hpf_freq", "hpf_on", "bell2_gain", "bell2_on", "bell2_freq", "bell2_q"};
        return true;
    }
    bool has_multiband = true;
};

struct Session {
    model::History h;
    std::vector<model::Id> tracks;
    model::Id next = 0;
    Session() : h(model::new_session(settings())) {
        for (const char* n : {"Bass", "Pad"}) {
            model::AddTrack t;
            t.track = h.current().next_id;
            t.playlist = t.track + 1;
            t.name = n;
            t.playlist_name = std::string(n) + ".01";
            t.mix.input = {0};
            std::string err;
            if (!h.apply(t, err)) std::fprintf(stderr, "setup: %s\n", err.c_str());
            tracks.push_back(t.track);
        }
        next = h.current().next_id;
    }
    static model::SessionSettings settings() {
        model::SessionSettings s;
        s.name = "Test";
        return s;
    }
    StripLookup strips() {
        return [this](const std::string& key, StripSlots& s) {
            if (key == "bus") {
                s.op_id = 0;
                s.name = "Master";
                s.free = {0, 1};
                return true;
            }
            s.op_id = static_cast<model::Id>(std::stoull(key));
            s.name = "Track";
            s.free = {2, 3, 4};
            return true;
        };
    }
    std::function<model::Id()> ids() {
        return [this] { return next++; };
    }
    const std::vector<model::Insert>& inserts(int t) const { return h.current().edit->tracks[static_cast<std::size_t>(t)]->inserts; }
};

analyze::MixBalanceProposal proposal_for(const Session& s) {
    analyze::MixBalanceProposal p = report().proposal;
    p.tracks.clear();
    for (std::size_t i = 0; i < s.tracks.size(); ++i) {
        analyze::TrackChain t;
        t.track_id = std::to_string(s.tracks[i]);
        t.chain.steps.push_back(eq_step({{"hpf_on", 1}, {"hpf_freq", 30}, {"bell1_gain", -2.0 - double(i)}, {"bell1_freq", 2800}}));
        p.tracks.push_back(std::move(t));
    }
    return p;
}

int test_apply_tracks_is_one_undo_step() {
    Session s;
    Resolver r;
    const auto p = proposal_for(s);
    const auto before0 = s.inserts(0), before1 = s.inserts(1);
    model::Compound plan;
    std::string why;
    CHECK(build_mix_apply(p, Scope::Tracks, apply_label("rock"), r, s.strips(), s.ids(), plan, why));
    CHECK_EQ_STR(plan.label, "Mix Balance: Rock");
    CHECK(plan.ops.size() == 2);  // the bus is not in this scope
    CHECK(s.h.apply(model::Operation(plan), why));
    CHECK(s.inserts(0).size() == 1 && s.inserts(1).size() == 1);
    CHECK(s.inserts(0)[0].slot == 2);  // the first free slot, after the strip's own chain
    CHECK_EQ_STR(s.inserts(0)[0].plugin.id, "urn:sonora:native:eq");
    CHECK(s.h.undo());  // one undo restores every strip
    CHECK(s.inserts(0) == before0 && s.inserts(1) == before1);
    CHECK(s.h.redo() && s.inserts(0).size() == 1 && s.inserts(1).size() == 1);
    return 0;
}

// The native eq is 2 in / 2 out; the engine refuses it on a mono track, so a
// mono strip must be given the "-mono" twin (plugins/native/format).
int test_a_mono_strip_gets_the_mono_plugin() {
    Session s;
    Resolver r;
    const auto p = proposal_for(s);
    const StripLookup mono = [&](const std::string& k, StripSlots& o) {
        const bool ok = s.strips()(k, o);
        o.channels = k == "bus" ? 2 : 1;
        return ok;
    };
    model::Compound plan;
    std::string why;
    CHECK(build_mix_apply(p, Scope::All, "x", r, mono, s.ids(), plan, why) && plan.ops.size() == 3);
    for (const auto& m : plan.ops) {
        const auto* add = m.get_if<model::AddInsert>();
        CHECK(add != nullptr);
        CHECK_EQ_STR(add->plugin.id, add->track == 0 ? "urn:sonora:native:eq" : "urn:sonora:native:eq-mono");
    }
    return 0;
}

int test_apply_scopes_pick_their_strips() {
    Session s;
    Resolver r;
    const auto p = proposal_for(s);
    model::Compound plan;
    std::string why;
    CHECK(build_mix_apply(p, Scope::Bus, "x", r, s.strips(), s.ids(), plan, why) && plan.ops.size() == 1);
    const auto* add = plan.ops[0].get_if<model::AddInsert>();
    CHECK(add && add->track == 0);  // the mix bus is the Master's chain
    CHECK(build_mix_apply(p, Scope::All, "x", r, s.strips(), s.ids(), plan, why) && plan.ops.size() == 3);
    analyze::MixBalanceProposal none;
    CHECK(!build_mix_apply(none, Scope::All, "x", r, s.strips(), s.ids(), plan, why));
    CHECK_EQ_STR(why, "There is nothing to apply for this scope.");
    return 0;
}

int test_apply_writes_the_edited_values() {
    Session s;
    Resolver r;
    auto p = proposal_for(s);
    p.tracks[0].chain.steps[0].params[2].value = -4.5;  // an edit inside the limits
    model::Compound plan;
    std::string why;
    CHECK(build_mix_apply(p, Scope::Tracks, "x", r, s.strips(), s.ids(), plan, why));
    const auto* add = plan.ops[0].get_if<model::AddInsert>();
    bool gain = false;
    for (const auto& q : add->params) gain = gain || (q.key == "bell1_gain" && q.value == -4.5f);
    CHECK(gain);
    return 0;
}

int test_apply_refuses_whole() {
    Session s;
    Resolver r;
    auto p = proposal_for(s);
    model::Compound plan;
    std::string why;
    // Too few free slots on one strip: nothing is half applied.
    StripLookup tight = [&](const std::string& k, StripSlots& o) {
        s.strips()(k, o);
        if (k == "bus") o.free = {};
        return true;
    };
    CHECK(!build_mix_apply(p, Scope::All, "x", r, tight, s.ids(), plan, why));
    CHECK_EQ_STR(why, "Needs 1 free insert slot on Bus; it has 0.");
    CHECK(s.inserts(0).empty());
    // A parameter the plugin does not have.
    p.tracks[0].chain.steps[0].params.push_back({"bell3_gain", -1.0});
    CHECK(!build_mix_apply(p, Scope::Tracks, "x", r, s.strips(), s.ids(), plan, why));
    CHECK_EQ_STR(why, "The eq plugin has no parameter 'bell3_gain'; nothing was applied.");
    // A plugin that is not installed.
    p.tracks[0].chain.steps[0].params.pop_back();
    analyze::ProposalStep mb;
    mb.plugin_id = "multiband";
    p.tracks[1].chain.steps.push_back(mb);
    r.has_multiband = false;
    CHECK(!build_mix_apply(p, Scope::Tracks, "x", r, s.strips(), s.ids(), plan, why));
    CHECK_EQ_STR(why, "The multiband plugin is not installed here.");
    // A strip the session no longer has.
    StripLookup gone = [](const std::string&, StripSlots&) { return false; };
    CHECK(!build_mix_apply(p, Scope::Tracks, "x", r, gone, s.ids(), plan, why));
    return 0;
}

int test_labels() {
    CHECK_EQ_STR(apply_label("hip-hop"), "Mix Balance: Hip-hop");
    CHECK_EQ_STR(apply_label("reference"), "Mix Balance: reference");
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_band_rows_before_now_target_and_chip();
    failed += test_chip_words_follow_the_analyzers_scale();
    failed += test_no_target_is_not_a_zero();
    failed += test_metric_rows();
    failed += test_masking_pairs_sorted_and_leader_kept();
    failed += test_limit_chips();
    failed += test_cells_are_clamped_at_the_limit();
    failed += test_cell_keys_round_trip();
    failed += test_cards_in_mixer_order_with_reasons();
    failed += test_reasons_from_the_analysers_own_lines();
    failed += test_cards_after_the_eighth_start_folded();
    failed += test_apply_tracks_is_one_undo_step();
    failed += test_a_mono_strip_gets_the_mono_plugin();
    failed += test_apply_scopes_pick_their_strips();
    failed += test_apply_writes_the_edited_values();
    failed += test_apply_refuses_whole();
    failed += test_labels();
    return failed ? 1 : 0;
}
