// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fader moves of Mix Balance in the window's model (ADR-0315, amendment
// 2026-12-27): rows the operator accepts one by one, the scopes that move
// faders, a target that is chosen and not guessed, and the operations: gain
// only, refused when a fader moved meanwhile, and taken back.
#include <map>

#include "mix_balance_test_support.h"
#include "sonora/ui_mix_balance/mix_balance_levels.h"

using namespace sonora::ui_mix_balance;
using namespace sonora::ui_mix_balance::test;
namespace model = sonora::model;

namespace {

analyze::MixBalanceReport with_levels(bool inserts) {
    analyze::MixBalanceReport r = report(inserts);
    r.proposal.levels = {{"2", 3.0, "too quiet around 80 Hz against the reference"},
                         {"3", -2.0, "too loud around 400 Hz against the reference"}};
    return r;
}

Config faders() {
    Config c = config();
    c.tracks[1].fader_db = -6.0;
    return c;
}

int rows_are_accepted_one_by_one() {
    MixBalanceModel m(faders());
    run_to(m, outcome(with_levels(false)));
    View v = m.view();
    CHECK(v.levels.size() == 2 && v.enabled.apply);
    CHECK_EQ_STR(v.levels[0].name, "Bass");
    CHECK_EQ_STR(v.levels[0].from, "-6.0 dB");
    CHECK_EQ_STR(v.levels[0].to, "-3.0 dB");
    CHECK_EQ_STR(v.levels[0].change, "+3.0 dB");
    CHECK(v.levels[0].accepted && v.levels[1].accepted);

    const auto before = m.result_serial();
    CHECK(m.accept_level("3", false));
    CHECK(!m.accept_level("1", false));  // no move is proposed for it
    CHECK(m.result_serial() != before);
    CHECK(m.accepted_levels().size() == 1 && m.accepted_levels()[0].track_id == "2");
    CHECK(m.state() == State::Edited);
    CHECK(m.accept_level("2", false));
    CHECK(!m.view().enabled.apply);  // nothing left to do
    CHECK(m.accept_level("2", true) && m.view().enabled.apply);

    m.mark_applied();
    CHECK(!m.accept_level("2", false));
    CHECK(m.view().status.find("Put faders back") != std::string::npos);
    return 0;
}

int scopes_say_what_moves() {
    MixBalanceModel m(faders());
    run_to(m, outcome(with_levels(true)));
    CHECK(m.accepted_levels().size() == 2);
    m.set_apply_scope(Scope::Bus);
    CHECK(m.accepted_levels().empty() && m.view().enabled.apply);
    m.set_apply_scope(Scope::Levels);
    CHECK(m.accepted_levels().size() == 2 && m.view().enabled.apply);
    CHECK(!scope_has_steps(m.proposal(), Scope::Levels));  // no insert goes with it
    m.set_apply_scope(Scope::Tracks);
    CHECK(m.accepted_levels().size() == 2);
    return 0;
}

int a_target_is_chosen_not_guessed() {
    Config c = config();
    c.start_target = "";
    MixBalanceModel m(c);
    CHECK(m.state() == State::NoReference && !m.can_analyse() && m.view().reference_mode);
    CHECK(!m.view().provisional_line);
    m.set_reference_mode(false);  // "Genre" pressed, none picked yet
    CHECK(m.state() == State::NoReference && !m.can_analyse());
    CHECK_EQ_STR(m.view().status, "Choose a reference file, or pick a genre.");
    CHECK(m.set_genre("rock") && m.can_analyse());
    return 0;
}

int gains_are_read_again_when_a_run_starts() {
    MixBalanceModel m(faders());
    TrackInfo bass = m.config().tracks[1];
    bass.fader_db = -4.0;
    bass.gain_db = -5.0;
    m.update_gains({bass});
    MixRequest r;
    CHECK(m.make_request(r) && r.tracks[1].gain_db == -5.0);
    std::string name;
    double fader = 0.0;
    CHECK(m.fader_read("2", name, fader) && name == "Bass" && fader == -4.0);
    CHECK(!m.fader_read("99", name, fader));
    return 0;
}

int the_operations_change_the_gain_and_nothing_else() {
    std::map<std::string, model::TrackMix> strips;
    strips["2"].track = 2;
    strips["2"].gain_db = -6.0f;
    strips["2"].pan = 0.25f;
    strips["2"].mute = true;
    const FaderLookup now = [&](const std::string& id, model::TrackMix& out) {
        const auto it = strips.find(id);
        if (it != strips.end()) out = it->second;
        return it != strips.end();
    };
    double read_db = -6.0;
    const FaderRead read = [&](const std::string&, std::string& name, double& f) {
        name = "Bass";
        f = read_db;
        return true;
    };
    model::Compound out;
    std::vector<FaderMove> moved;
    std::string why;
    CHECK(append_level_ops({{"2", 3.0, "x"}}, read, now, out, moved, why));
    const auto* set = out.ops.at(0).get_if<model::SetMix>();
    CHECK(set && set->mix.gain_db == -3.0f && set->mix.pan == 0.25f && set->mix.mute);
    CHECK(moved.size() == 1 && moved[0].before_db == -6.0f && moved[0].after_db == -3.0f);

    // Applied, then taken back; a fader moved since stays.
    strips["2"].gain_db = -3.0f;
    int kept = 0;
    model::Compound back = restore_fader_ops(moved, now, kept);
    CHECK(back.ops.size() == 1 && kept == 0 && back.ops[0].get_if<model::SetMix>()->mix.gain_db == -6.0f);
    strips["2"].gain_db = -1.0f;
    back = restore_fader_ops(moved, now, kept);
    CHECK(back.ops.empty() && kept == 1);

    // The operator moved the fader while the analysis ran, or removed the track.
    model::Compound none;
    CHECK(!append_level_ops({{"2", 3.0, "x"}}, read, now, none, moved, why) && none.ops.empty());
    CHECK(why.find("Bass moved since the analysis") != std::string::npos);
    CHECK(!append_level_ops({{"9", 3.0, "x"}}, read, now, none, moved, why) && none.ops.empty());
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += rows_are_accepted_one_by_one();
    failed += scopes_say_what_moves();
    failed += a_target_is_chosen_not_guessed();
    failed += gains_are_read_again_when_a_run_starts();
    failed += the_operations_change_the_gain_and_nothing_else();
    if (failed == 0) std::printf("test_ui_mix_balance_levels: all passed\n");
    return failed == 0 ? 0 : 1;
}
