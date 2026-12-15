// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild end to end (ADR-0379 §5-§6, plan §7): a synthetic muddy,
// harsh, dull-in-the-presence guitar bounce against a synthetic reference. The
// closed loop of the spectral match ends within tolerance or says why not; the
// proposal passes the contract (schema /2, rebuild_within_tolerance when it
// claims the tolerance); the rendered files are what Apply checks; the filter
// written to disk reproduces the rendered audio. Bounded passes, no clock.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "gr_pipeline.h"
#include "gr_render_files.h"
#include "guitar_rebuild_synth.h"
#include "sonora/audio_file_reader.h"
#include "sonora/spectral_match/sidecar.h"

using namespace sonora::analyze;
using namespace sonora::analyze::guitar_rebuild;
using namespace sonora::analyze::test;
namespace api = sonora::api;
namespace spectral_match = sonora::spectral_match;
namespace fs = std::filesystem;

namespace {

constexpr double kSeconds = 8.0;

StereoBuffer muddy_harsh_guitar() {
    return shaped(bus_from({{80, 12000}}, 0.1, kSeconds, 41), [](double f) {
        return bump_db(f, 300, 0.6, 5.0) + bump_db(f, 2200, 0.7, -4.0) + bump_db(f, 3300, 0.17, 4.0) + bump_db(f, 6500, 0.5, 3.0);
    });
}

StereoBuffer reference_mix() {
    return shaped(bus_from({{80, 12000}}, 0.1, kSeconds, 42, -4.0),
                  [](double f) { return bump_db(f, 2200, 0.7, 1.0) + bump_db(f, 6500, 0.5, -3.0); });
}

std::string slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

void test_closed_loop_and_files() {
    PipelineOptions opt;
    opt.isolate = IsolateMode::None;  // the reference is already the guitars
    opt.excerpt_seconds = kSeconds;
    PipelineResult out;
    bool cancelled = true;
    std::string err;
    const StereoBuffer bounce = muddy_harsh_guitar();
    check(run_guitar_rebuild(reference_mix(), bounce, opt, out, cancelled, err) && !cancelled, "solved: " + err);
    const api::RebuildProposal& p = out.proposal;
    std::fprintf(stderr, "  passes %u, stop %s, loop error %s, clamped %zu, verdict '%s', bells %zu, layers %zu\n", p.predicted.iterations,
                 api::rebuild_stop_name(p.predicted.stop), "-", out.clamped_bins, out.verdict.c_str(), p.corrective_eq.size(), p.layers.size());
    for (double hz : {100.0, 130.0, 151.0, 170.0, 200.0, 300.0, 600.0, 1000.0, 2200.0, 3300.0, 4900.0, 6500.0}) {
        const std::size_t i = static_cast<std::size_t>(std::llround(96.0 * std::log2(hz / 80.0)));
        std::fprintf(stderr, "  %5.0f Hz: current %6.2f target %6.2f predicted %6.2f gain %5.2f\n", hz, p.current.curve.db[i], p.target.curve.db[i],
                     p.predicted.measure.curve.db[i], p.match_gain.db[i]);
    }
    check(p.predicted.iterations >= 1 && p.predicted.iterations <= spectral_match::kMaxPasses, "at most 50 passes");
    check(p.predicted.stop == api::RebuildStop::WithinTolerance, "the match ends within tolerance: " + out.verdict);
    check(p.predicted.stop != api::RebuildStop::WithinTolerance || out.verdict.empty(), "no verdict is left over when it does");
    check(out.matched.frames() == bounce.frames() && out.matched.rate == bounce.rate, "the filtered bounce keeps the bounce's length and rate");
    check(p.corrective_eq.size() <= api::kMaxRebuildEqBands && api::rebuild_eq_insert_count(p.corrective_eq) <= api::kMaxRebuildEqInserts,
          "the bell preview fits eight inserts");
    check(std::fabs(p.predicted.loudness_delta_lu) <= 0.5, "loudness within 0.5 LU");
    const auto B = static_cast<std::size_t>(api::RebuildRegion::Body);
    check(p.predicted.measure.band_db[B] < p.current.band_db[B] - 1.0, "the muddy body is brought down");

    const fs::path dir = fs::temp_directory_path() / "dsp_guitar_rebuild_solver_session";
    fs::remove_all(dir);
    check(write_render(dir.string(), "Guitar bounce.wav", "ref.wav", out, err), "render written: " + err);
    check(p.render.rendered() && p.render.audio_file == "Audio Files/Guitar bounce match.wav", "render names the WAV under Audio Files/");
    std::string why;
    check(api::validate_rebuild_proposal(p, why), "the proposal is valid for the contract: " + why);
    api::RebuildProposal back;
    check(api::decode_rebuild_proposal(api::encode_rebuild_proposal(p), back, why) && back == p, "and survives its JSON: " + why);

    sonora::AudioFileReader r;
    check(r.open((dir / p.render.audio_file).string(), err), "the WAV opens: " + err);
    check(r.channels() == 2 && r.floating() && r.sample_rate() == 48000 && r.frames() == std::int64_t(bounce.frames()),
          "stereo float, 48 kHz, the bounce's length");
    spectral_match::GainCurve g;
    check(spectral_match::decode_gain_file(slurp(dir / p.render.gains_file), g, why) && g.gain_db == out.gain.gain_db, "the gain file holds the curve: " + why);
    spectral_match::Sidecar sc;
    check(spectral_match::decode_sidecar(slurp(dir / p.render.sidecar), sc, why) && sc.passes == int(p.predicted.iterations), "the sidecar decodes: " + why);
    StereoBuffer again;
    check(filter_stereo(g, spectral_match::Phase::Minimum, bounce, again, err), "re-filtered from the file");
    double worst = 0.0;
    std::vector<float> back_l(bounce.frames() * 2);
    r.read(0, std::int64_t(bounce.frames()), back_l.data());
    for (std::size_t i = 0; i < bounce.frames(); i += 97) worst = std::max(worst, std::fabs(double(back_l[2 * i]) - again.l[i]));
    check(worst < 1e-5, "the written WAV is the stored curve applied to the bounce (worst " + std::to_string(worst) + ")");
    fs::remove_all(dir);
}

void test_cancel_is_honoured() {
    std::atomic<bool> stop{true};
    PipelineOptions opt;
    opt.isolate = IsolateMode::None;
    opt.excerpt_seconds = kSeconds;
    opt.solve.cancel = &stop;
    opt.match.cancel = &stop;
    PipelineResult out;
    bool cancelled = false;
    std::string err;
    check(run_guitar_rebuild(reference_mix(), muddy_harsh_guitar(), opt, out, cancelled, err) && cancelled, "a raised flag ends the loop at once");
}

}  // namespace

int main() {
    test_closed_loop_and_files();
    test_cancel_is_honoured();
    if (failures() == 0) std::puts("dsp_guitar_rebuild_solver: ok");
    return failures() == 0 ? 0 : 1;
}
