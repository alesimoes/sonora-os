// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant end to end on synthetic mixes with a known imbalance
// and loudness (ADR-0318, plan §7), with the real processors:
//   1 +4 dB at 250 Hz, -18 LUFS            4 already crushed, -9 LUFS
//   2 -5 dB above 6 kHz, -20 LUFS          5 quiet intro and a loud chorus
//   3 a wide sub-bass (side at 60 Hz)      6 broadcast target, -23 LUFS
//   7 a dynamic mix asked for far more than the crest limit allows
// Each: the whole-song result lands on the target (+-0.5 LU), under the
// ceiling, balanced inside the tolerances, and says honestly what it could
// not do. The crushed mix and the over-ambitious one must FAIL honestly: the
// crest limit is hard, so loudness does not win by over-limiting.
// Also: determinism, cancellation, and the report's JSON.
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>

#include "master_excerpt.h"
#include "master_pipeline.h"
#include "master_renderer.h"
#include "master_searcher.h"
#include "master_space.h"
#include "master_cases.h"
#include "master_synth.h"
#include "sonora/analyze/master_report.h"

using namespace sonora::analyze;
using namespace sonora::analyze::mtest;

namespace {

void case_1_bump_at_250() {
    MixSpec m;
    m.bump_db = 4.0;
    m.lufs = -18.0;
    m.seed = 11;
    Case c = run_case("1 +4dB@250 -18LUFS", m, LoudnessTarget{});
    print(c);
    common_checks(c);
    check_lands(c);
    const ProposalStep* eq = mst::find_step(c.report.proposal, "eq");
    check(eq && mst::find_param(*eq, "bell1_gain") && mst::find_param(*eq, "bell1_gain")->value < -1.0 &&
              std::fabs(std::log2(mst::find_param(*eq, "bell1_freq")->value / 250.0)) < 0.6,
          "1: a corrective cut near 250 Hz");
    int at250 = 0;
    for (int i = 0; i < kThirdOctaveBands; ++i)
        if (kThirdOctaveHz[i] == 250.0) at250 = i;
    check(std::fabs(c.report.after.deviation_db[at250]) < std::fabs(c.report.before.deviation_db[at250]) - 1.5,
          "1: 250 Hz is closer to the curve after than before");
    check(!c.report.fix_in_mix, "1: nothing to fix in the mix");
}

void case_2_dull_top() {
    MixSpec m;
    m.shelf_db = -5.0;
    m.lufs = -20.0;
    m.seed = 12;
    Case c = run_case("2 -5dB>6k -20LUFS", m, LoudnessTarget{});
    print(c);
    common_checks(c);
    check_lands(c);
    double boost = 0.0;
    const ProposalStep* con = mst::find_step(c.report.proposal, "mastering");
    if (con) boost = mst::find_param(*con, "high_gain")->value + mst::find_param(*con, "highmid_gain")->value;
    check(boost > 3.0, "2: the console adds the missing top (high + high-mid " + std::to_string(boost) + " dB)");
}

void case_3_wide_sub() {
    MixSpec m;
    m.sub_side = 0.6;
    m.lufs = -16.0;
    m.seed = 13;
    Case c = run_case("3 wide sub -16LUFS", m, LoudnessTarget{});
    print(c);
    common_checks(c);
    check_lands(c);
    const ProposalStep* im = mst::find_step(c.report.proposal, "imager");
    check(im && mst::find_param(*im, "width_low")->value < 100.0, "3: WidthLow moves toward mono");
    check(c.report.after.low_side_db < c.report.before.low_side_db - 3.0, "3: the low-end side energy falls");
    check(c.report.after.correlation > c.report.before.correlation, "3: the correlation improves");
}

void case_4_already_crushed() {
    MixSpec m;
    m.crush = 4.0;
    m.punch = 0.1;
    m.lufs = -9.0;
    m.seed = 14;
    Case c = run_case("4 crushed -9LUFS", m, LoudnessTarget{});
    print(c);
    common_checks(c);
    const MasterReport& r = c.report;
    check(r.before.plr_db < mst::kDensePlrDb, "4: the mix really is dense (PLR " + std::to_string(r.before.plr_db) + ")");
    // Honest: it says so, and does not squash a mix with no dynamics left.
    check(r.fix_in_mix && r.fix_in_mix_reason.find("dense") != std::string::npos, "4: reported as fix in the mix, dense");
    check(r.cost.gr_peak_db < 1.0 && crest_loss_db(r.cost) < 1.0, "4: no over-limiting (GR " + std::to_string(r.cost.gr_peak_db) + ")");
    check(r.after.integrated_lufs <= r.before.integrated_lufs + 0.01, "4: never made louder than it was");
    check(std::fabs(r.after.integrated_lufs - r.target.lufs) <= 0.5, "4: turned down to the target, nothing more");
    const FeatureResidual* crest = row(r, "crest_loss");
    check(crest && crest->note.find("already dense") != std::string::npos, "4: the crest row says the mix itself is dense");
}

void case_5_quiet_intro() {
    MixSpec m;
    m.seconds = 24.0;
    m.quiet_intro_s = 10.0;
    m.quiet_db = -18.0;
    m.lufs = -19.0;
    m.seed = 15;
    Case c = run_case("5 quiet intro+chorus", m, LoudnessTarget{}, 10.0, 5.0);
    print(c);
    common_checks(c);
    check_lands(c);
    check(c.report.after.quiet_gr_db <= 1.0, "5: the quiet part is not pumped (" + std::to_string(c.report.after.quiet_gr_db) + " dB)");
}

void case_6_broadcast() {
    MixSpec m;
    m.lufs = -16.0;
    m.bump_db = 3.0;
    m.seed = 16;
    Case c = run_case("6 broadcast -23LUFS", m, destination_target(MasterDestination::Broadcast));
    print(c);
    common_checks(c);
    check_lands(c);
    check(c.report.cost.gr_peak_db < 1.0, "6: turning down needs no limiting");
}

void case_7_asks_too_much() {
    MixSpec m;
    m.lufs = -26.0;
    m.punch = 0.9;
    m.decay_s = 0.04;
    m.seed = 17;
    Case c = run_case("7 too dynamic for -12", m, LoudnessTarget{});
    print(c);
    common_checks(c);
    const MasterReport& r = c.report;
    check(r.before.plr_db > 16.0, "7: the mix is dynamic (PLR " + std::to_string(r.before.plr_db) + ")");
    const FeatureResidual* lufs = row(r, "integrated_lufs");
    check(lufs && lufs->verdict != Verdict::Green && r.after.integrated_lufs < r.target.lufs - 0.5,
          "7: the target is NOT reached by over-limiting");
    check(lufs && lufs->note.find("limiting") != std::string::npos && lufs->note.find("lower the target") != std::string::npos,
          "7: the note says what it would have taken");
    check(row(r, "crest_loss")->verdict == Verdict::Green, "7: the crest limit is respected, not bought");
    check(r.cost.gr_peak_db > 0.5, "7: it still used the limiter within the limit");
}

void test_determinism() {
    MixSpec m;
    m.seconds = 4.0;  // repeatability does not depend on length; long enough for the 3 s loudness window
    m.bump_db = 4.0;
    m.seed = 21;
    auto once = [&m](int workers) {
        g_workers = workers;
        Case c = run_case("determinism x" + std::to_string(workers), m, LoudnessTarget{}, 4.0);
        std::string text, err;
        check(master_report_to_json(c.report, text, err), "determinism: report writes");
        return text;
    };
    const std::string one = once(1), four = once(4);
    check(one == four, "the same mix and seed give the same report, to the byte, on 1 worker and on 4");
    g_workers = 4;
}

void test_cancel_and_refusal() {
    MixSpec m;
    m.bump_db = 4.0;
    m.seed = 22;
    const StereoBuffer song = make_mix(m);
    mst::MasterRunOptions o;
    o.curve = mst::sonora_curve();
    o.budget = 100;
    o.loud_excerpt_s = 10.0;
    mst::NativeMasterRenderer renderer;
    mst::MasterAnalyser measurer;
    mst::CmaMasterSearcher searcher = make_searcher();
    Silent progress;
    progress.stop_after = 3;
    MasterReport r;
    bool cancelled = false;
    std::string err;
    check(mst::run_master(song, o, renderer, measurer, searcher, progress, r, cancelled, err) && cancelled,
          "a cancel mid-search ends with no report");
    check(progress.calls <= 4, "and stops within an evaluation");

    mst::MasterRunOptions bad = o;
    bad.target.destination = MasterDestination::Streaming;  // a preset with a hand-set figure
    bad.target.lufs = -13.0;
    Silent p2;
    check(!mst::run_master(song, bad, renderer, measurer, searcher, p2, r, cancelled, err) && err.find("preset") != std::string::npos,
          "a target that is not a destination's row is refused");
}

}  // namespace

// Not a ctest entry: the wall time of a real run on a 60 s song with the
// default 30 s + 10 s excerpt, for the PR to quote (`test_analyze_master_search long`).
void case_long_run() {
    MixSpec m;
    m.seconds = 60.0;
    m.quiet_intro_s = 12.0;
    m.quiet_db = -15.0;
    m.bump_db = 4.0;
    m.lufs = -18.0;
    m.seed = 41;
    Case c = run_case("long 60s default excerpt", m, LoudnessTarget{}, mst::kLoudExcerptS, mst::kQuietExcerptS);
    print(c);
    common_checks(c);
    std::printf("long run: %.1f s wall, %d workers, %u hardware threads, %d evaluations\n", c.seconds, g_workers,
                std::thread::hardware_concurrency(), c.report.evaluations);
}

// Each case is its own ctest entry (one argument), so a case that takes
// seconds does not make one suite of a minute; no argument runs them all.
int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const std::string which = argc > 1 ? argv[1] : "all";
    struct Entry {
        const char* name;
        void (*fn)();
    };
    const Entry entries[] = {{"1", case_1_bump_at_250}, {"2", case_2_dull_top},        {"3", case_3_wide_sub},
                             {"4", case_4_already_crushed}, {"5", case_5_quiet_intro}, {"6", case_6_broadcast},
                             {"7", case_7_asks_too_much},   {"determinism", test_determinism},
                             {"cancel", test_cancel_and_refusal}, {"long", case_long_run}};
    bool ran = false;
    for (const Entry& e : entries)
        if ((which == "all" && std::string(e.name) != "long") || which == e.name) {
            e.fn();
            ran = true;
        }
    if (!ran) {
        std::fprintf(stderr, "unknown case '%s'\n", which.c_str());
        return 2;
    }
    if (failures()) return 1;
    std::printf("analyze_master_search %s: ok\n", which.c_str());
    return 0;
}
