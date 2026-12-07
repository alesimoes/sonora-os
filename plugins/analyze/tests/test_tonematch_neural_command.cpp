// SPDX-License-Identifier: GPL-3.0-or-later
//
// `sonora-analyze tonematch-neural` as a command (ADR-0323 §5, ADR-0046): the
// exit code of every refusal, and runs end to end on synthetic WAV files with
// the real child-process runner and a trainer script that obeys the protocol
// (tests/data/fake_trainer.sh). The command's source is compiled into this
// test, so exit codes and the cancel flag run without a subprocess of ours;
// the cancel is a real SIGTERM, caught the way main.cpp catches it. The
// messages on stderr are checked by the CLI tests in cmake/tonematch_neural.cmake.
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <sched.h>

#include "commands.h"
#include "fit_files.h"
#include "model_run.h"
#include "sonora/analyze/tonematch_neural.h"
#include "sonora/analyze/tonematch_neural_fakes.h"
#include "tonematch_synth.h"
#include "trainer_posix.h"

using namespace sonora::analyze;
using namespace sonora::analyze::test;
namespace ntm = sonora::tonematch;
namespace fs = std::filesystem;

namespace {

std::atomic<bool> g_cancel{false};
extern "C" void on_term(int) { g_cancel.store(true); }

std::string nets(const char* f) { return std::string(TMN_NETS_DIR) + "/" + f; }

std::string slurp(const std::string& p) {
    std::string s;
    neural::read_file(p, s);
    return s;
}

// stdout of one run, the progress lines.
struct Captured {
    int rc = -1;
    std::vector<std::string> lines;
};

Captured run(const std::vector<std::string>& args) {
    std::ostringstream buf;
    std::streambuf* old = std::cout.rdbuf(buf.rdbuf());
    Captured c;
    c.rc = app::run_tonematch_neural_command(args, g_cancel);
    std::cout.rdbuf(old);
    std::istringstream in(buf.str());
    for (std::string l; std::getline(in, l);) c.lines.push_back(l);
    return c;
}

void set_trainer(const char* mode, const std::string& lines_file, const char* weights = "distributable") {
    setenv("SONORA_TRAIN_SH", FAKE_TRAINER, 1);
    setenv("FAKE_TRAINER_MODE", mode, 1);
    setenv("FAKE_TRAINER_LINES", lines_file.c_str(), 1);
    setenv("FAKE_TRAINER_MODEL", nets("tiny.nam").c_str(), 1);
    setenv("FAKE_TRAINER_ECO", nets("lstm_1x16.nam").c_str(), 1);
    setenv("FAKE_TRAINER_WEIGHTS", weights, 1);
}

bool contains(const std::vector<std::string>& v, const std::string& what) {
    for (const auto& s : v)
        if (s.find(what) != std::string::npos) return true;
    return false;
}

std::vector<std::string> assets_in(const std::string& session) {
    std::vector<std::string> names;
    const fs::path d = fs::path(session) / "assets" / "tonematch";
    if (fs::exists(d))
        for (const auto& e : fs::directory_iterator(d)) names.push_back(e.path().filename().string());
    return names;
}

int temp_leftovers(const std::string& tmp) {
    int n = 0;
    for (const auto& e : fs::directory_iterator(tmp))
        if (e.path().filename().string().rfind("sonora-tmn-", 0) == 0) ++n;
    return n;
}

void test_refusals(const std::string& dir) {
    const std::string ok = "--region";
    check(run({}).rc == 2, "no arguments is usage (2)");
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav"}).rc == 2, "no --session is usage (2)");
    check(run({"ref.wav", "--di", "d.wav", "--session", dir}).rc == 2, "no --region is usage (2)");
    check(run({"ref.wav", ok, "0:3", "--di", "d.wav", "--session", dir}).rc == 2, "a 3 s region is usage (2)");
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav", "--session", dir, "--mode", "capture"}).rc == 2,
          "capture mode without --dry is usage (2)");
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav", "--session", dir, "--mode", "mix", "--dry", "x.wav"}).rc == 2,
          "--dry with another mode is usage (2)");
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav", "--session", dir, "--mode", "tape"}).rc == 2, "unknown mode (2)");
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav", "--session", dir, "--budget", "huge"}).rc == 2, "unknown budget (2)");
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav", "--session", dir, "--good-enough", "maybe"}).rc == 2, "bad --good-enough (2)");
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav", "--session", dir, "--bogus", "x"}).rc == 2, "unknown option (2)");
    check(run({"a.wav", "b.wav", ok, "0:10", "--di", "d.wav", "--session", dir}).rc == 2, "two references (2)");

    setenv("SONORA_TRAIN_SH", "/nonexistent/train.sh", 1);
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav", "--session", dir}).rc == 1, "no trainer installed: failed (1), before any file is read");
    set_trainer("ok", "/dev/null");
    check(run({"ref.wav", ok, "0:10", "--di", "d.wav", "--session", dir + "/missing"}).rc == 1, "a missing session folder fails (1)");
    check(run({dir + "/nothing.wav", ok, "0:10", "--di", dir + "/nothing_di.wav", "--session", dir}).rc == 1, "a missing reference fails (1)");
}

// Audio: a network's wet of a DI, as files.
struct Files {
    std::string ref, di, dry, session, lines;
};

void make_files(const std::string& dir, Files& f) {
    sonora::ampcab::NamModel net;
    std::string bytes, err;
    check(neural::read_file(nets("tiny.nam"), bytes) && sonora::ampcab::parse_nam(bytes, &net, &err), "load the truth network");
    const MonoBuffer dry = synth_di(14.0, 7, 1.3);
    MonoBuffer wet;
    check(neural::run_nam(net, dry, wet, err), err);
    // The wet file lags the dry by 300 samples, as a reamp's interface does.
    MonoBuffer lagged = wet;
    for (std::size_t i = lagged.samples.size(); i-- > 0;) lagged.samples[i] = i >= 300 ? wet.samples[i - 300] : 0.0f;
    f.ref = dir + "/secret-reference-name.wav";
    f.dry = dir + "/dry.wav";
    f.di = dir + "/di.wav";
    // The DI is the same playing as the dry (seed and spacing): a different
    // note schedule moves the features by more than the gates, so even the
    // truth network lost to the chain.
    check(write_wav(f.ref, lagged) && write_wav(f.dry, dry) && write_wav(f.di, synth_di(12.0, 7, 1.3)), "write the files");
    // A stem for the isolated case is the wet without the lag; a mix adds a band.
    check(write_wav(dir + "/stem.wav", wet) && write_wav(dir + "/mix.wav", mix_at(wet, synth_band(14.0), -3.0)), "write stem and mix");
    f.lines = dir + "/lines.txt";
    std::ofstream l(f.lines);
    for (const std::string& line : fakes::fake_trainer_lines(2)) l << line << '\n';
    f.session = dir + "/session";
    fs::create_directories(f.session);
}

void test_isolated(const std::string& dir, const Files& f, const std::string& tmp) {
    set_trainer("ok", f.lines);
    const std::string out = dir + "/isolated.json";
    const Captured c = run({dir + "/stem.wav", "--region", "1:11", "--di", f.di, "--session", f.session, "--out", out});
    check(c.rc == 0, "isolated run: exit 0 (rc " + std::to_string(c.rc) + ")");
    TonematchNeuralReport r;
    check(parse_neural_report(slurp(out), r).empty(), "the report parses through its contract");
    check(r.mode == ntm::Mode::Isolated && r.kept == Kept::Neural && r.has_model,
          "a guitar-only stem is detected as Isolated and the network is kept");
    check(ntm::tier_within(r.tier, ntm::Tier::Matched), "never above Matched");
    bool phases_ok = !c.lines.empty();
    for (const std::string& l : c.lines) {
        TrainerProgress p;
        phases_ok = phases_ok && parse_progress_line(l, p).empty();
    }
    check(phases_ok, "every stdout line is a progress line of the contract");
    TrainerProgress last;
    check(!c.lines.empty() && parse_progress_line(c.lines.back(), last).empty() && last.phase == FitPhase::Verifying, "the last line is the verifying phase");
    check(contains(c.lines, "\"fitting\"") && contains(c.lines, "\"baseline\""), "baseline and the trainer's fitting lines both reach stdout");

    const std::vector<std::string> names = assets_in(f.session);
    check(names.size() == 3, "model, eco and card are in the session: " + std::to_string(names.size()));
    for (const std::string& n : names) {
        const std::string text = slurp(f.session + "/assets/tonematch/" + n);
        check(text.find("secret") == std::string::npos, "the reference's file name is nowhere in " + n);
        check(n.size() > 4 && n.substr(n.size() - 4) != ".wav", "no audio in the session: " + n);
    }
    check(temp_leftovers(tmp) == 0, "the work folder, which held the reference's audio, is gone");
    std::printf("  isolated: baseline %.3f neural %.3f tier %s\n", r.baseline_score, r.neural_score, ntm::tier_name(r.tier));

    // The same model again: content-addressed, nothing new.
    const Captured again = run({dir + "/stem.wav", "--region", "1:11", "--di", f.di, "--session", f.session, "--out", out});
    check(again.rc == 0 && assets_in(f.session).size() == 3, "the same fit twice stores one set of files");
}

void test_capture(const std::string& dir, const Files& f) {
    set_trainer("ok", f.lines);
    const std::string session = dir + "/session_capture";
    fs::create_directories(session);
    const std::string out = dir + "/capture.json";
    const Captured c = run({f.ref, "--region", "1:11", "--di", f.di, "--dry", f.dry, "--session", session, "--out", out});
    check(c.rc == 0, "capture run: exit 0 (rc " + std::to_string(c.rc) + ")");
    TonematchNeuralReport r;
    check(parse_neural_report(slurp(out), r).empty() && r.mode == ntm::Mode::Capture, "a --dry makes it capture mode");
    const FeatureRow* esr = nullptr;
    for (const auto& row : r.features)
        if (row.name == "esr") esr = &row;
    check(esr && esr->residual < 0.01f, "the 300-sample lag was aligned away: held-out ESR is small");
    std::printf("  capture: tier %s esr %.5f\n", ntm::tier_name(r.tier), esr ? esr->residual : -1.0f);
    check(r.kept == Kept::Neural && r.tier != ntm::Tier::NotReached, "capture: network kept with a tier");
}

void test_mix(const std::string& dir, const Files& f) {
    set_trainer("ok", f.lines);
    const std::string session = dir + "/session_mix";
    fs::create_directories(session);
    const std::string out = dir + "/mix.json";
    unsetenv("SONORA_STEMS_MODEL");
    const Captured c = run({dir + "/mix.wav", "--region", "1:11", "--di", f.di, "--session", session, "--out", out});
    check(c.rc == 0, "mix run: exit 0 (rc " + std::to_string(c.rc) + ")");
    TonematchNeuralReport r;
    check(parse_neural_report(slurp(out), r).empty(), "report parses");
    check(r.mode == ntm::Mode::Mix, "drums and bass under the guitar: detected as a Mix");
    check(ntm::tier_within(r.tier, ntm::Tier::Approximate), "a mix is never above Approximate");
    for (const std::string& n : assets_in(session))
        if (n.find(".card.json") != std::string::npos) {
            sonora::json::Value root;
            sonora::json::Error perr;
            ntm::TonematchBlock b;
            check(sonora::json::parse(slurp(session + "/assets/tonematch/" + n), root, perr) &&
                      ntm::read_tonematch(*root.find("tonematch"), b).empty() && b.separator_id == "hpss",
                  "the card names the fallback separator: " + b.separator_id);
        }
    // --mode overrides the detector.
    const Captured forced = run({dir + "/mix.wav", "--region", "1:11", "--di", f.di, "--session", session, "--mode", "isolated", "--out", out});
    TonematchNeuralReport rf;
    check(forced.rc == 0 && parse_neural_report(slurp(out), rf).empty() && rf.mode == ntm::Mode::Isolated, "--mode isolated overrides the detector");
}

void test_trainer_failure(const std::string& dir, const Files& f) {
    set_trainer("crash", f.lines);
    const std::string session = dir + "/session_crash";
    fs::create_directories(session);
    const std::string out = dir + "/crash.json";
    const Captured c = run({dir + "/stem.wav", "--region", "1:11", "--di", f.di, "--session", session, "--out", out});
    TonematchNeuralReport r;
    check(c.rc == 0 && parse_neural_report(slurp(out), r).empty() && r.kept == Kept::Chain && !r.has_model,
          "a trainer that exits 3: the chain's report, exit 0");
    check(assets_in(session).empty(), "and nothing is written to the session");
}

void test_cancel(const std::string& dir, const Files& f) {
    set_trainer("cancel", f.lines);
    std::signal(SIGTERM, on_term);  // the way main.cpp turns SIGTERM into the flag
    g_cancel = false;
    const std::string session = dir + "/session_cancel";
    fs::create_directories(session);
    const std::string out = dir + "/cancel.json";
    const Captured c = run({dir + "/stem.wav", "--region", "1:11", "--di", f.di, "--session", session, "--out", out});
    check(c.rc == 130, "a SIGTERM while training exits 130 (rc " + std::to_string(c.rc) + ")");
    TonematchNeuralReport r;
    check(parse_neural_report(slurp(out), r).empty() && r.stop == FitStop::Cancelled,
          "the report says cancelled");
    check(r.kept == Kept::Neural ? assets_in(session).size() == 3 : assets_in(session).empty(),
          "the model is stored only when it was kept");
    g_cancel = false;
    std::signal(SIGTERM, SIG_DFL);

    // Cancelled before anything: no report, no trainer.
    g_cancel = true;
    std::remove((dir + "/early.json").c_str());
    const Captured early = run({dir + "/stem.wav", "--region", "1:11", "--di", f.di, "--session", session, "--out", dir + "/early.json"});
    check(early.rc == 130 && !fs::exists(dir + "/early.json"), "a cancel before the fit: 130, no report");
    g_cancel = false;
}

struct NullSink final : neural::ProgressSink {
    void on_progress(const TrainerProgress&) override {}
};

// Gone: no such process, or a zombie its new parent has not reaped yet.
enum class Exit { gone, exiting, alive };

// The kernel closes a dying task's files (our EOF) before it turns zombie, so
// right after run() returns a killed grandchild can still read 'R'. PF_EXITING
// (flags 0x4, field 9) is set at the start of do_exit, before the files go:
// a task with it is already dying, one without it was never killed.
Exit exit_state(const std::string& pid) {
    std::ifstream st("/proc/" + pid + "/stat");
    if (!st) return Exit::gone;
    std::string line;
    std::getline(st, line);
    const std::size_t paren = line.rfind(')');
    if (paren == std::string::npos) return Exit::gone;
    std::istringstream rest(line.substr(paren + 1));
    std::string state, skip;
    unsigned long flags = 0;
    rest >> state >> skip >> skip >> skip >> skip >> skip >> flags;
    if (state == "Z" || state == "X") return Exit::gone;
    constexpr unsigned long kPfExiting = 0x4;
    return (flags & kPfExiting) ? Exit::exiting : Exit::alive;
}

// Waits on the exit itself, not on a deadline: it returns false at once for a
// task that is not dying, and otherwise for as long as do_exit is advancing.
bool process_gone(const std::string& pid) {
    for (;;) {
        const Exit e = exit_state(pid);
        if (e != Exit::exiting) return e == Exit::gone;
        sched_yield();
    }
}

// A cancel stops what the trainer script started, not only the script: the
// fake leaves a grandchild holding its stdout, as train.sh's python
// subshell did. run() returns only at EOF on that pipe, so its return proves
// every holder is dead; the grandchild must not have finished its "training".
void test_cancel_reaches_grandchild(const std::string& dir, const Files& f) {
    set_trainer("grandchild", f.lines);
    const fs::path job_dir = fs::path(dir) / "grandchild_job";
    fs::remove_all(job_dir);
    fs::create_directories(job_dir);
    const std::string job = (job_dir / "job.json").string(), pidfile = (job_dir / "pid").string();
    std::ofstream(job) << "{}\n";
    setenv("FAKE_TRAINER_PIDFILE", pidfile.c_str(), 1);
    std::signal(SIGTERM, on_term);
    g_cancel = false;
    app::PosixTrainerRunner runner(FAKE_TRAINER);
    NullSink sink;
    std::string err;
    const bool ok = runner.run(job, g_cancel, sink, err);
    std::signal(SIGTERM, SIG_DFL);
    check(ok, "a cancelled trainer is a clean stop: " + err);
    std::string pid = slurp(pidfile);
    while (!pid.empty() && (pid.back() == '\n' || pid.back() == ' ')) pid.pop_back();
    check(!pid.empty() && process_gone(pid), "the trainer's grandchild is gone after the cancel (pid " + pid + ")");
    check(!fs::exists(job_dir / "out" / "grandchild-finished") && !fs::exists(job_dir / "out" / "result.json"),
          "the grandchild neither finished nor wrote a result");
    g_cancel = false;
    unsetenv("FAKE_TRAINER_PIDFILE");
}

}  // namespace

int main() {
    const std::string dir = scratch_dir("neural_command");
    const std::string tmp = dir + "/tmp";
    fs::create_directories(tmp);
    setenv("TMPDIR", tmp.c_str(), 1);
    setenv("SONORA_DSP_QUICK", "1", 1);
    test_refusals(dir);
    Files f;
    make_files(dir, f);
    test_isolated(dir, f, tmp);
    test_capture(dir, f);
    test_mix(dir, f);
    test_trainer_failure(dir, f);
    test_cancel(dir, f);
    test_cancel_reaches_grandchild(dir, f);
    if (failures()) {
        std::fprintf(stderr, "%d check(s) failed\n", failures());
        return 1;
    }
    std::puts("tonematch neural command: all checks passed");
    return 0;
}
