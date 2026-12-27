// SPDX-License-Identifier: GPL-3.0-or-later
//
// A Master run on a synthetic song (plan native-mastering-v2 section 7, rows 7
// and 24): the measures find what was put in, the master reaches the target
// under the ceiling, the report round-trips, and the command's exit codes.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

#include "commands.h"
#include "master_synth.h"
#include "sonora/analyze/master2.h"
#include "sonora/lossy_export.h"
#include "sonora/wav_writer.h"

using namespace sonora::analyze;
namespace mst = sonora::analyze::master2;
namespace con = sonora::native::mastering2;
namespace fs = std::filesystem;
using mtest::check;

namespace {

constexpr double kPi2 = 6.283185307179586;

// Noise whose balance is even, a kick at 60 Hz twice a second, one low note
// standing out at 86 Hz, and a narrow peak at 9.2 kHz.
StereoBuffer song(double seconds) {
    StereoBuffer b;
    b.sample_rate = mtest::kRate;
    const auto n = static_cast<std::size_t>(seconds * b.sample_rate);
    b.left.resize(n);
    b.right.resize(n);
    mtest::Rng noise(5), side(6);
    double low = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = double(i) / b.sample_rate, beat = std::fmod(t, 0.5);
        low += 0.03 * ((noise.uniform() - 0.5) - low);
        const double kick = 0.35 * std::exp(-beat / 0.08) * std::sin(kPi2 * 60.0 * beat);
        const double note = 0.06 * std::sin(kPi2 * 86.0 * t), hat = 0.004 * std::sin(kPi2 * 9200.0 * t);
        const double mid = kick + note + hat + 0.8 * low, wide = 0.02 * (side.uniform() - 0.5);
        b.left[i] = static_cast<float>(mid + wide);
        b.right[i] = static_cast<float>(mid - wide);
    }
    return b;
}

bool write_wav(const std::string& path, const StereoBuffer& b) {
    std::vector<float> both(b.left.size() * 2);
    for (std::size_t i = 0; i < b.left.size(); ++i) both[2 * i] = b.left[i], both[2 * i + 1] = b.right[i];
    sonora::WavWriter w;
    return w.open(path, static_cast<uint32_t>(b.sample_rate), 2, sonora::WavWriter::Format::Float32, 0) &&
           w.write(both.data(), b.left.size()) && w.close();
}

void test_measures(const StereoBuffer& b) {
    mst::Figures f;
    std::string error;
    check(mst::measure(b, f, error), "measured: " + error);
    check(std::fabs(f.kick_hz - 60.0) < 4.0, "the kick is found at 60 Hz, not " + std::to_string(f.kick_hz));
    check(f.low_worst_db > 1.0 && f.low_worst_hz > 75.0 && f.low_worst_hz < 100.0,
          "the note at 86 Hz stands out, not " + std::to_string(f.low_worst_hz));
    bool hat = false;
    for (const con::Resonance& r : f.resonances) hat = hat || std::fabs(r.hz - 9200.0) < 300.0;
    check(hat, "the peak at 9.2 kHz is found");
    check(f.input == con::kInputOk, "a clean mix is not called clipped or limited");
}

void test_run(const StereoBuffer& b) {
    mst::Request r;
    mst::Report report;
    std::string error;
    check(mst::run(b, r, report, nullptr, error), "run: " + error);
    for (std::uint32_t s = 0; s < con::kStages; ++s) {
        const mst::StagePlan& stage = report.plan.stage[s];
        check(!stage.reasons.empty(), "stage " + std::to_string(s + 1) + " has a reason");
        if (stage.on) check(!stage.reasons[0].figures.empty(), "stage " + std::to_string(s + 1) + " gives its number");
    }
    check(std::fabs(report.after.integrated_lufs - r.target_lufs) <= 0.3,
          "the master is at the target, not at " + std::to_string(report.after.integrated_lufs));
    check(report.after.true_peak_dbtp <= r.ceiling_dbtp + 0.05,
          "under the ceiling, not at " + std::to_string(report.after.true_peak_dbtp));

    const std::string text = mst::write_report(report, error);
    mst::ReportView view;
    check(!text.empty() && mst::read_report(text, view, error), "the report reads back: " + error);
    check(view.stage[con::kStageLowEnd].on == report.plan.stage[con::kStageLowEnd].on, "stages as written");
    check(view.stage[con::kStageLowEnd].set.size() == report.plan.stage[con::kStageLowEnd].set.size(), "settings too");
    check(!view.stage[0].reasons.empty() && !view.profile.empty(), "words and profile");

    std::string bad = text;
    bad.replace(bad.find("\"s01_trim\""), 10, "\"s01_mirt\"");
    const double lufs = view.after_lufs;
    check(!mst::read_report(bad, view, error) && view.after_lufs == lufs, "an unknown setting is refused whole");
    check(!mst::read_report("{}", view, error) && !mst::read_report("nonsense", view, error), "so is what is no report");

    check(!mst::run(b, r, report, [] { return true; }, error) && error.empty(), "a cancelled run is not an error");
}

void test_command(const StereoBuffer& b) {
    const fs::path dir = fs::temp_directory_path() / ("sonora-master2-" + std::to_string(::getpid()));
    fs::create_directories(dir);
    const std::string wav = (dir / "mix.wav").string(), out = (dir / "r.json").string(), prof = (dir / "p.json").string();
    check(write_wav(wav, b), "test mix written");
    std::atomic<bool> cancel{false};
    using app::run_master2_command;
    check(run_master2_command({wav, "--manual", "0"}, cancel) == 2, "there is no stage 0");
    check(run_master2_command({wav, "--set", "novalue"}, cancel) == 2, "--set without a value");
    check(run_master2_command({wav, "--manual", "5", "--set", "s05_nothing=1"}, cancel) == 1, "an unknown setting fails");
    const int rc = run_master2_command(
        {wav, "--destination", "loud", "--manual", "5", "--set", "s05_level=20", "--out", out, "--profile", prof}, cancel);
    check(rc == 0, "the command writes its report");
    std::stringstream text, profile;
    text << std::ifstream(out).rdbuf();
    profile << std::ifstream(prof).rdbuf();
    mst::ReportView view;
    std::string error;
    check(mst::read_report(text.str(), view, error), "it reads back: " + error);
    sonora::LossyRegistry codecs;
    std::string none;
    sonora::register_builtin_lossy_codecs(codecs, none);
    check(codecs.available(sonora::LossyCodec::Mp3) == (view.mp3_peak_dbtp > -200.0), "an MP3 figure where there is an encoder");
    if (view.mp3_peak_dbtp > -200.0)
        check(std::fabs(view.mp3_peak_dbtp - view.after_peak_dbtp) < 3.0,
              "the MP3 peaks near the master, not at " + std::to_string(view.mp3_peak_dbtp));
    check(view.target_lufs == -9.0 && view.stage[4].manual && view.stage[4].set.empty(), "its options were heard");
    con::Profile p;
    check(con::read_profile(profile.str(), p, error) && p.measured, "the profile too: " + error);
    cancel = true;
    check(run_master2_command({wav}, cancel) == 130, "cancelled");
    std::error_code ec;
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    const StereoBuffer b = song(12.0);
    test_measures(b);
    test_run(b);
    test_command(b);
    if (mtest::failures() == 0) std::puts("master2 run: ok");
    return mtest::failures() == 0 ? 0 : 1;
}
