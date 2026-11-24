// SPDX-License-Identifier: GPL-3.0-or-later
#include "seat_pipeline.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "bed_render.h"
#include "seat_region.h"
#include "seat_searcher.h"
#include "sonora/analyze/vocal_glue_report.h"
#include "sonora/dsp/loudness.h"
#include "sonora/json/json.h"
#include "tone_isolate.h"
#include "vg_audio.h"

namespace sonora::analyze::vocalglue {
namespace {

namespace fs = std::filesystem;
namespace json = sonora::json;

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

bool quick() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

bool write_text(const std::string& path, const std::string& text, std::string& error) {
    if (path.empty()) {
        std::cout << text << std::flush;
        return true;
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f.good()) {
        error = path + ": cannot write the report";
        return false;
    }
    return true;
}

class StderrProgress final : public SearchProgress {
public:
    explicit StderrProgress(const std::atomic<bool>& cancel) : cancel_(cancel) {}
    void on_evaluation(int evaluation, int budget, double best_cost, const std::vector<FeatureResidual>&) override {
        const int pct = budget > 0 ? 100 * evaluation / budget : 100;
        if (pct >= next_) {
            std::fprintf(stderr, "vocalglue: seat %d%% (%d/%d, cost %.2f)\n", pct, evaluation, budget, best_cost);
            next_ = pct - pct % 10 + 10;
        }
    }
    bool cancelled() const override { return cancel_.load(); }

private:
    const std::atomic<bool>& cancel_;
    int next_ = 0;
};

double integrated_lufs(const std::vector<float>& x, double rate) {
    dsp::LoudnessMeter m;
    m.prepare(rate, 1, nullptr, false);
    constexpr std::size_t kBlock = 4096;
    for (std::size_t i = 0; i < x.size(); i += kBlock) {
        const float* ch[1] = {x.data() + i};
        m.process(ch, static_cast<std::uint32_t>(std::min(kBlock, x.size() - i)));
    }
    return m.integrated_lufs();
}

std::string stem_of(const std::string& s) {
    std::string out = s;
    for (char& c : out)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') c = '_';
    return out.empty() ? "vocal" : out;
}

// A/B at matched loudness (plan §1, step 4): current against proposed, the
// louder side turned down so the ear compares tone, not level.
bool write_ab(const SeatOptions& o, const std::string& stem, double rate, const MonoBuffer& vocal,
              const std::vector<float>& bed, const SeatRender& best, std::string& error) {
    std::vector<float> a(vocal.samples.size()), b(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        a[i] = vocal.samples[i] + bed[i];
        b[i] = best.vocal[i] + best.returns[i] + best.bed[i];
    }
    const double la = integrated_lufs(a, rate), lb = integrated_lufs(b, rate);
    double ga = 0.0, gb = 0.0;
    if (std::isfinite(la) && std::isfinite(lb) && la > -100.0 && lb > -100.0) (lb > la ? gb : ga) = -std::fabs(lb - la);
    const float fa = static_cast<float>(std::pow(10.0, ga / 20.0)), fb = static_cast<float>(std::pow(10.0, gb / 20.0));
    for (float& v : a) v *= fa;
    for (float& v : b) v *= fb;
    std::error_code ec;
    fs::create_directories(o.ab_dir, ec);
    if (ec) {
        error = o.ab_dir + ": cannot create the folder";
        return false;
    }
    const std::string base = (fs::path(o.ab_dir) / (stem + "_seat_")).string();
    if (!write_wav_float(base + "A.wav", "", rate, {&a}, error) || !write_wav_float(base + "B.wav", "", rate, {&b}, error))
        return false;
    json::Value root = json::Value::object();
    root.set("pass", json::Value::string("vocalglue.seat_ab"));
    root.set("schema", json::Value::integer(kVocalGlueReportSchema));
    root.set("a", json::Value::string(stem + "_seat_A.wav"));
    root.set("b", json::Value::string(stem + "_seat_B.wav"));
    root.set("a_lufs", tonematch_json::num(la));
    root.set("b_lufs", tonematch_json::num(lb));
    root.set("a_gain_db", tonematch_json::num(ga));
    root.set("b_gain_db", tonematch_json::num(gb));
    std::string text;
    if (!json::write(root, text, error)) return false;
    std::fprintf(stderr, "vocalglue: A/B at matched loudness (B %+.2f dB, A %+.2f dB) in %s\n", gb, ga, o.ab_dir.c_str());
    return write_text((fs::path(o.ab_dir) / "seat_ab.json").string(), text, error);
}

bool reference_target(const SeatOptions& o, SeatTarget& target, std::string& error) {
    if (o.ref.empty()) return true;
    if (!(o.ref_to_s - o.ref_from_s >= kSeatMinRegionSeconds) || o.ref_to_s - o.ref_from_s > kSeatRegionSeconds) {
        error = "the reference region must be 5 to 30 seconds";
        return false;
    }
    MonoBuffer ref, stem;
    if (!read_mono_file(o.ref, o.ref_from_s, o.ref_to_s, ref, error)) return false;
    // The harmonic stem of the median-filter split: the sustained voice, not the drums.
    // Approximate by construction (it keeps any sustained instrument too).
    if (!tonematch::isolate_guitar(ref, IsolateMode::Hpss, stem, error)) return false;
    return reference_seat_target(stem.samples, stem.sample_rate, target, error);
}

}  // namespace

int run_seat(const SeatOptions& o, const std::atomic<bool>& cancel) {
    std::string error;
    // Refused up front, before any render: the planner can only place a keyed
    // compressor on a track (ADR-0058: SetInsertKey locates a track), while the
    // search measures ducking on the whole bed, so no target (a bus the model
    // cannot key, a track the search did not duck) would be what was measured.
    if (o.ducking)
        return fail("seat: --ducking is not available yet: the model keys an insert on a track only (ADR-0058) and the "
                    "search measures ducking on the whole bed; see ADR-0312");
    SessionBedRenderer renderer;
    if (!renderer.load(o.session, error)) return fail(error);
    model::Id vid = 0;
    if (!renderer.find_track(o.track, vid, error)) return fail(error);
    const double rate = renderer.sample_rate();

    SeatSearchExtras extras;
    if (!reference_target(o, extras.target, error)) return fail(error);

    // The analysed region: given, else the densest 30 s of the vocal.
    double from_s = o.at_from_s, to_s = o.at_to_s;
    if (!(to_s > from_s)) {
        std::vector<float> whole;
        if (!renderer.render_track(vid, 0.0, 0.0, whole, error)) return fail(error);
        const std::size_t at = densest_start(whole, rate, kSeatRegionSeconds);
        from_s = double(at) / rate;
        to_s = std::min(double(whole.size()) / rate, from_s + kSeatRegionSeconds);
    }
    if (to_s - from_s < kSeatMinRegionSeconds) return fail("seat: the vocal's region is shorter than 5 s");
    if (cancel.load()) return 130;

    BedRenderRequest req;
    req.session_path = o.session;
    req.track_id = std::to_string(vid);
    req.region = {from_s, to_s};
    SeatSearchRequest sr;
    if (!renderer.render_split(req, sr.vocal, extras.bed, error)) return fail(error);
    sr.bed.sample_rate = sr.vocal.sample_rate;
    sr.bed.samples = extras.bed.sum();
    sr.bed_track_ids = extras.bed.track_ids;
    sr.budget = o.budget > 0 ? o.budget : (quick() ? kSeatSearchBudgetQuick : kSeatSearchBudget);
    for (const auto& line : renderer.left_out()) std::fprintf(stderr, "vocalglue: left out: %s\n", line.c_str());
    std::fprintf(stderr, "vocalglue: seat on '%s', %.1f s from %.1f s, %zu bed track(s) may take a cut\n",
                 renderer.track_name(vid).c_str(), to_s - from_s, from_s, extras.bed.tracks.size());

    CmaSeatSearcher searcher(extras);
    StderrProgress progress(cancel);
    SeatSearchResult result;
    if (!searcher.search(sr, progress, result, error)) return fail(error);
    if (result.cancelled || cancel.load()) return 130;

    SeatReport report;
    report.track_id = req.track_id;
    report.reference = o.ref.empty() ? std::string() : fs::path(o.ref).filename().string();
    report.region_start_s = from_s;
    report.region_end_s = to_s;
    report.evaluations = result.evaluations;
    report.budget = sr.budget;
    report.stopped_at_budget = result.stopped_at_budget;
    report.before = result.before;
    report.after = result.after;
    report.proposal = result.proposal;
    std::string text;
    if (!seat_report_to_json(report, text, error)) return fail(error);
    if (!o.ab_dir.empty() &&
        !write_ab(o, stem_of(renderer.track_name(vid)), rate, sr.vocal, sr.bed.samples, searcher.best_render(), error))
        return fail(error);
    if (!write_text(o.out, text, error)) return fail(error);
    return 0;
}

}  // namespace sonora::analyze::vocalglue
