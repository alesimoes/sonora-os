// SPDX-License-Identifier: GPL-3.0-or-later
//
// Mix Balance's fader moves (ADR-0315, amendment 2026-12-27): a track that is
// too loud or too quiet against the reference is moved the right way and by
// about the right amount, the tracks of one role move together, a mix that
// already matches is left alone, a guessed genre moves nothing, a provisional
// curve only nudges, and the report carries the moves through its parser.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commands.h"
#include "mb_levels.h"
#include "mixbalance_synth.h"
#include "sonora/analyze/mix_balance_report.h"

using namespace sonora::analyze;
using namespace sonora::analyze::mixbalance;
using namespace sonora::analyze::test;
namespace app = sonora::analyze::app;

namespace {

double move_of(const std::vector<LevelMove>& moves, const std::string& id) {
    for (const auto& m : moves)
        if (m.track_id == id) return m.gain_db;
    return 0.0;
}

Manifest manifest_of(const std::vector<MixTrackInput>& tracks) {
    Manifest m;
    for (const auto& t : tracks) {
        ManifestTrack x;
        x.id = t.track_id;
        x.file = t.track_id + ".wav";
        x.role = t.track_id == "bass" ? "bass" : "other";
        m.tracks.push_back(x);
    }
    return m;
}

LevelGoal goal_from(const std::vector<MixTrackInput>& tracks) {
    LevelGoal g;
    std::string err;
    check(level_goal_of_reference(sum_tracks(tracks), g, err), "the reference measures: " + err);
    return g;
}

void a_wrong_fader_is_moved_the_right_way() {
    const LevelGoal goal = goal_from(standard_tracks({}));
    Sources off;
    off.bass_db = -6.0;
    off.lead_db = 6.0;
    const std::vector<MixTrackInput> mix = standard_tracks(off);
    const std::vector<LevelMove> moves = propose_levels(manifest_of(mix), mix, "", goal);
    check(move_of(moves, "bass") >= 3.0, "a bass 6 dB low is raised: " + std::to_string(move_of(moves, "bass")));
    check(move_of(moves, "lead") <= -3.0, "a lead 6 dB high is lowered: " + std::to_string(move_of(moves, "lead")));
    check(std::fabs(move_of(moves, "pad")) <= 2.5 && std::fabs(move_of(moves, "hats")) <= 2.5,
          "what was right moves little: pad " + std::to_string(move_of(moves, "pad")) + ", hats " +
              std::to_string(move_of(moves, "hats")));
    for (const auto& m : moves) {
        check(std::fabs(m.gain_db) >= kLevelMinMoveDb && std::fabs(m.gain_db) <= kLevelMaxDb, "a move inside its bounds");
        check(std::fabs(m.gain_db / kLevelStepDb - std::round(m.gain_db / kLevelStepDb)) < 1e-9, "in half decibels");
        check(m.reason.find(m.gain_db < 0.0 ? "too loud" : "too quiet") == 0 &&
                  m.reason.find("the reference") != std::string::npos,
              "with its reason: " + m.reason);
    }
}

void a_matching_mix_is_left_alone() {
    const std::vector<MixTrackInput> mix = standard_tracks({});
    check(propose_levels(manifest_of(mix), mix, "", goal_from(mix)).empty(), "nothing moves on a mix that matches");
    std::vector<MixTrackInput> louder = mix;  // the same balance, 5 dB up: a level, not a balance
    for (auto& t : louder)
        for (float& s : t.audio.samples) s *= 1.78f;
    check(propose_levels(manifest_of(louder), louder, "", goal_from(mix)).empty(), "nor on the same mix played louder");
}

void one_role_moves_together_and_an_off_track_does_not() {
    const LevelGoal goal = goal_from(standard_tracks({}));
    Sources off;
    off.bass_db = -6.0;
    std::vector<MixTrackInput> mix = standard_tracks(off);
    MixTrackInput second = mix[0], silent = mix[0];
    second.track_id = "bass_di";
    silent.track_id = "off";
    for (float& s : second.audio.samples) s *= 0.1f;
    for (float& s : silent.audio.samples) s = 0.0f;
    mix.push_back(second);
    mix.push_back(silent);
    Manifest m = manifest_of(mix);
    m.tracks[4].role = "bass";
    m.tracks[5].role = "bass";
    m.tracks[5].gain_db = -140.0;
    const std::vector<LevelMove> moves = propose_levels(m, mix, "", goal);
    check(move_of(moves, "bass") > 0.0 && move_of(moves, "bass") == move_of(moves, "bass_di"),
          "the two bass tracks move by the same amount");
    check(move_of(moves, "off") == 0.0, "a track that is off is not moved");
}

void a_provisional_curve_only_nudges() {
    const std::vector<MixTrackInput> mix = standard_tracks({});
    MixTarget t;
    t.provisional = true;
    t.curve.genre = MixGenre::Rock;
    t.curve.spectrum_db = {20, 0, 0, 0, 0, 0, 0, 0};  // asks for far more bass than one pass may give
    for (const auto& m : propose_levels(manifest_of(mix), mix, "", level_goal_of_curve(t))) {
        check(std::fabs(m.gain_db) <= kLevelMaxProvisionalDb, "at most 4 dB against a curve nobody measured");
        check(m.reason.find("provisional") != std::string::npos, "and the reason says provisional: " + m.reason);
    }
}

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

void the_command_reports_them() {
    ::setenv("SONORA_MIX_TARGETS", MIXBALANCE_TARGETS, 1);
    ::setenv("SONORA_DSP_QUICK", "1", 1);
    const std::string dir = scratch_dir("mixbalance_levels"), out = dir + "/report.json";
    Sources off;
    off.bass_db = -6.0;
    std::string m;
    for (const auto& t : standard_tracks(off)) {
        check(write_wav(dir + "/" + t.track_id + ".wav", t.audio), "wav written");
        m += std::string(m.empty() ? "" : ", ") + "{\"id\": \"" + t.track_id + "\", \"file\": \"" + t.track_id + ".wav\"}";
    }
    std::ofstream(dir + "/manifest.json", std::ios::binary | std::ios::trunc) << "{\"tracks\": [" << m << "]}";
    check(write_wav(dir + "/ref.wav", sum_tracks(standard_tracks({}))), "reference written");
    const std::atomic<bool> go{false};
    MixBalanceReport r;
    std::string err;
    check(app::run_mixbalance_command({"--tracks", dir + "/manifest.json", "--reference", dir + "/ref.wav", "--out", out}, go) == 0 &&
              parse_mix_balance_report(slurp(out), MixLimits{}, r, err),
          "a reference run reports: " + err);
    check(move_of(r.proposal.levels, "bass") >= 3.0, "the bass fader is in the report");
    check(r.after.bus_spectrum.db[1] > r.before.bus_spectrum.db[1] + 1.0,
          "before is the mix as heard; after, with the fader moved, has more in 60-150 Hz");
    // No target named: the genre is a guess, and a guess moves no fader.
    check(app::run_mixbalance_command({"--tracks", dir + "/manifest.json", "--out", out}, go) == 0 &&
              parse_mix_balance_report(slurp(out), MixLimits{}, r, err),
          "an auto run reports: " + err);
    check(r.proposal.levels.empty(), "a guessed genre moves no fader");
    check(r.message.find("guessed from the spectrum") != std::string::npos, "and the report says it guessed: " + r.message);
}

void the_contract_refuses_a_bad_move() {
    MixBalanceProposal p;
    std::string err;
    p.levels = {{"1", 3.0, "too quiet"}};
    check(mix_proposal_valid(p, MixLimits{}, err) && !p.empty(), "a level alone is a proposal: " + err);
    p.levels = {{"1", 9.5, "x"}};
    check(!mix_proposal_valid(p, MixLimits{}, err), "beyond the fader limit is refused");
    p.levels = {{"1", 3.0, "x"}, {"1", 2.0, "y"}};
    check(!mix_proposal_valid(p, MixLimits{}, err), "two moves for one track are refused");
}

}  // namespace

int main() {
    a_wrong_fader_is_moved_the_right_way();
    a_matching_mix_is_left_alone();
    one_role_moves_together_and_an_off_track_does_not();
    a_provisional_curve_only_nudges();
    the_command_reports_them();
    the_contract_refuses_a_bad_move();
    if (failures() == 0) std::puts("test_analyze_mixbalance_levels: ok");
    return failures() == 0 ? 0 : 1;
}
