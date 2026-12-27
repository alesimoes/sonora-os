// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze mixbalance --tracks manifest.json [--target GENRE|auto]
//                [--reference ref.wav] [--region S:E] [--out p.json]   (ADR-0315)
//
// Measures the operator's tracks and their sum, compares the sum with a target
// (our own provisional genre curve, or the operator's reference mix) and
// proposes fader moves per track, then ordinary `eq` and `multiband` inserts per
// track and on the mix bus, found with those moves in place. `auto` guesses the
// genre from the spectrum, says so, and moves no fader on the guess.
// Settings come out, never audio (ADR-0011 §4.1). No network, no model; the
// reference is read and closed, only its measures are kept. The manifest format
// is in src/mix_balance/mb_manifest.h; the report's in mix_balance_report.h.
//
// Exit: 0 report written (amber and red verdicts, an empty proposal included:
// an honest result), 1 failed (unreadable file, a mix that is silent or too
// short, a table that does not load), 2 usage, 130 cancelled (ADR-0046). The
// report goes to --out, else to stdout; progress goes to stderr.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "chain_renderer.h"
#include "commands.h"
#include "mb_extractor.h"
#include "mb_levels.h"
#include "mb_manifest.h"
#include "mb_searcher.h"
#include "mb_targets.h"
#include "sonora/analyze/mix_balance_report.h"
#include "sonora/audio_file_reader.h"
#include "tone_audio.h"

namespace {

using namespace sonora::analyze;
using namespace sonora::analyze::mixbalance;
namespace fs = std::filesystem;

constexpr double kRate = tonematch::kAnalysisRate;
constexpr double kMaxReferenceSeconds = 300.0;

struct Options {
    std::string tracks;
    std::string target = "auto";
    bool target_given = false;
    std::string reference;
    std::string out;
    double start_s = 0.0;
    double end_s = 0.0;
    bool have_region = false;
};

int usage(const char* why = nullptr) {
    if (why) std::fprintf(stderr, "sonora-analyze: mixbalance: %s\n", why);
    std::fputs(
        "usage: sonora-analyze mixbalance --tracks manifest.json [--target GENRE|auto]"
        " [--reference ref.wav] [--region S:E] [--out p.json]\n",
        stderr);
    return 2;
}

int fail(const std::string& what) {
    std::fprintf(stderr, "sonora-analyze: %s\n", what.c_str());
    return 1;
}

bool parse_region(const std::string& v, Options& o) {
    const std::size_t colon = v.find(':');
    if (colon == std::string::npos) return false;
    char* end = nullptr;
    const std::string a = v.substr(0, colon), b = v.substr(colon + 1);
    o.start_s = std::strtod(a.c_str(), &end);
    if (a.empty() || *end != '\0') return false;
    o.end_s = std::strtod(b.c_str(), &end);
    if (b.empty() || *end != '\0') return false;
    o.have_region = true;
    return true;
}

bool parse_args(const std::vector<std::string>& args, Options& o, std::string& why) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.rfind("--", 0) != 0) return why = "unexpected argument '" + a + "'", false;
        if (i + 1 >= args.size()) return why = a + " needs a value", false;
        const std::string& v = args[++i];
        if (a == "--tracks") {
            o.tracks = v;
        } else if (a == "--target") {
            o.target = v;
            o.target_given = true;
        } else if (a == "--reference") {
            o.reference = v;
        } else if (a == "--region") {
            if (!parse_region(v, o)) return why = "--region wants S:E in seconds", false;
        } else if (a == "--out") {
            o.out = v;
        } else {
            return why = "unknown option " + a, false;
        }
    }
    MixGenre g;
    if (o.tracks.empty()) return why = "--tracks is required", false;
    if (!parse_mix_genre(o.target, g)) return why = "unknown target '" + o.target + "'", false;
    if (!o.reference.empty() && o.target_given) return why = "--target and --reference exclude each other", false;
    if (o.have_region && !(o.start_s >= 0.0 && o.end_s > o.start_s)) return why = "the region runs backwards", false;
    return true;
}

bool read_text(const std::string& path, std::string& text, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = path + ": cannot open";
        return false;
    }
    std::ostringstream s;
    s << f.rdbuf();
    text = s.str();
    return true;
}

// [first_s, last_s) of a WAV summed to mono; last_s <= 0 reads to the end.
bool read_mono(const std::string& path, double first_s, double last_s, MonoBuffer& out, std::string& error) {
    sonora::AudioFileReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    const double rate = double(r.sample_rate());
    const std::int64_t first = static_cast<std::int64_t>(first_s * rate);
    std::int64_t last = last_s > 0.0 ? static_cast<std::int64_t>(last_s * rate) : r.frames();
    if (first >= r.frames()) {
        error = path + ": the file is shorter than the region asked for";
        return false;
    }
    last = std::min(last, r.frames());  // a region past the end of a shorter track reads what there is
    const std::int64_t n = last - first;
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    std::vector<float> buf(static_cast<std::size_t>(n) * ch);
    if (r.read(first, n, buf.data()) != n) {
        error = path + ": read error";
        return false;
    }
    out.sample_rate = rate;
    out.samples.assign(static_cast<std::size_t>(n), 0.0f);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        float s = 0.0f;
        for (std::size_t c = 0; c < ch; ++c) s += buf[i * ch + c];
        out.samples[i] = s / float(ch);
    }
    return true;
}

bool quick_mode() {
    const char* q = std::getenv("SONORA_DSP_QUICK");
    return q && *q && std::string(q) != "0";
}

// Where the genre table is read from: SONORA_MIX_TARGETS if set (a per-machine
// table, still checked by the loader), else next to the binary (the build
// tree's data/) or in the installed layout (../share/sonora/analyze/).
bool find_targets_file(std::string& path, std::string& error) {
    if (const char* env = std::getenv("SONORA_MIX_TARGETS"); env && *env) {
        path = env;
        return true;
    }
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    std::vector<fs::path> tried;
    if (!ec) {
        tried.push_back(exe.parent_path() / "data" / "mix_targets.json");
        tried.push_back(exe.parent_path().parent_path() / "share" / "sonora" / "analyze" / "mix_targets.json");
    }
    for (const fs::path& p : tried)
        if (fs::exists(p, ec)) {
            path = p.string();
            return true;
        }
    error = "mix targets: mix_targets.json not found (looked in:";
    for (const fs::path& p : tried) error += " " + p.string();
    error += "); set SONORA_MIX_TARGETS or reinstall";
    return false;
}

// Every track at the analysis rate, with its gain, the same length (the
// shorter ones padded with silence: a pre-fader render of a track that ends
// early is silent after it).
bool load_tracks(const Options& o, const Manifest& m, const fs::path& dir, std::vector<MixTrackInput>& out,
                 double& region_s, std::string& error) {
    std::size_t longest = 0;
    for (const ManifestTrack& t : m.tracks) {
        const fs::path file = fs::path(t.file).is_absolute() ? fs::path(t.file) : dir / t.file;
        MonoBuffer raw, at48;
        if (!read_mono(file.string(), o.have_region ? o.start_s : 0.0, o.have_region ? o.end_s : 0.0, raw, error) ||
            !tonematch::resample_mono(raw, kRate, at48, error))
            return false;
        const float g = t.gain_db <= kTrackOffDb ? 0.0f : static_cast<float>(std::pow(10.0, t.gain_db / 20.0));
        for (float& s : at48.samples) s *= g;
        longest = std::max(longest, at48.samples.size());
        out.push_back({t.id, std::move(at48)});
    }
    for (auto& t : out) t.audio.samples.resize(longest, 0.0f);
    region_s = double(longest) / kRate;
    return true;
}

MonoBuffer sum_of(const std::vector<MixTrackInput>& tracks) {
    MonoBuffer s;
    s.sample_rate = kRate;
    s.samples.assign(tracks.front().audio.samples.size(), 0.0f);
    for (const auto& t : tracks)
        for (std::size_t i = 0; i < s.samples.size(); ++i) s.samples[i] += t.audio.samples[i];
    return s;
}

class CommandProgress final : public SearchProgress {
public:
    explicit CommandProgress(const std::atomic<bool>& cancel) : cancel_(cancel) {}
    void on_evaluation(int evaluation, int, double best_cost, const std::vector<FeatureResidual>&) override {
        std::fprintf(stderr, "mixbalance: step %d, summed residual %.2f\n", evaluation, best_cost);
    }
    bool cancelled() const override { return cancel_.load(); }

private:
    const std::atomic<bool>& cancel_;
};

// What the report tells the operator when nothing is proposed or something is
// unsaid by the numbers.
std::string message_for(const MixSearchResult& r, const std::vector<std::string>& notes) {
    std::string m;
    if (r.proposal.empty()) {
        bool within = true;
        for (const auto& x : r.proposal.residuals)
            if (x.family != "masking" && x.verdict != Verdict::Green) within = false;
        m = within ? "mix already within tolerance" : "nothing to apply: no setting within the limits improves the mix";
    }
    if (r.stopped_at_budget) m += (m.empty() ? "" : "; ") + std::string("stopped at the time budget");
    for (const std::string& n : notes)
        if (!n.empty()) m += (m.empty() ? "" : "; ") + n;
    return m;
}

bool write_report(const Options& o, const std::string& text, std::string& error) {
    if (o.out.empty()) {
        std::cout << text << std::flush;
        return true;
    }
    std::ofstream f(o.out, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f.good()) {
        error = o.out + ": cannot write the report";
        return false;
    }
    return true;
}

}  // namespace

namespace sonora::analyze::app {

int run_mixbalance_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    Options o;
    std::string why, error;
    if (!parse_args(args, o, why)) return usage(why.c_str());

    std::string text;
    Manifest manifest;
    if (!read_text(o.tracks, text, error) || !parse_manifest(text, manifest, error)) return fail(error);
    std::vector<MixTrackInput> tracks;
    double region_s = 0.0;
    if (!load_tracks(o, manifest, fs::path(o.tracks).parent_path(), tracks, region_s, error)) return fail(error);
    if (cancel.load()) return 130;

    MixSearchRequest req;
    MixBalanceReport report;
    LevelGoal goal;
    bool chosen = true;  // false: the target is a guess
    if (!o.reference.empty()) {
        MonoBuffer raw, ref48;
        if (!read_mono(o.reference, 0.0, kMaxReferenceSeconds, raw, error) || !tonematch::resample_mono(raw, kRate, ref48, error))
            return fail(error);
        const std::string name = fs::path(o.reference).filename().string();
        if (!reference_target(ref48, name, req.target, error) || !level_goal_of_reference(ref48, goal, error)) return fail(error);
        report.target = "reference";
        report.target_provisional = false;  // the operator's own mix is data, not a placeholder
        report.reference = name;
    } else {
        std::string path;
        MixTargetTable table;
        MixFeatures mix_shape;
        Spectrogram unused;
        MixGenre genre = MixGenre::Auto;
        parse_mix_genre(o.target, genre);
        if (!find_targets_file(path, error) || !load_mix_targets_file(path, table, error)) return fail(error);
        if (!extract_bus_features(sum_of(tracks), mix_shape, unused, error)) return fail(error);
        if (!resolve_mix_target(table, genre, mix_shape.bus_spectrum.db, req.target, error,
                                multi_instrument(manifest)))
            return fail(error);
        report.target = mix_genre_name(req.target.curve.genre);
        report.target_provisional = table.provisional;
        chosen = genre != MixGenre::Auto;
        goal = level_goal_of_curve(req.target);
    }

    req.tracks = std::move(tracks);
    std::string note;
    req.leader = choose_leader(manifest, req.tracks, note);
    req.masking = mask_rule(manifest, req.leader);
    std::string guess_note;
    if (!chosen) guess_note = "target guessed from the spectrum: " + report.target + "; pick a reference or a genre";

    // Faders first, then the inserts on the mix those faders make: an EQ found
    // on the unbalanced mix would correct the same fault a second time.
    std::vector<LevelMove> levels;
    if (chosen) levels = propose_levels(manifest, req.tracks, req.leader, goal);
    if (cancel.load()) return 130;
    NativeMixFeatureExtractor extractor;
    MixFeatures heard;
    if (!levels.empty()) {
        std::vector<MonoBuffer> as_heard;
        for (const auto& t : req.tracks) as_heard.push_back(t.audio);
        if (!extractor.extract(req.tracks, as_heard, sum_of(req.tracks), heard, error)) return fail(error);
        apply_levels(levels, req.tracks);
    }
    req.budget_seconds = quick_mode() ? kMixSearchBudgetSecondsQuick : kMixSearchBudgetSeconds;

    tonematch::NativeChainRenderer strip;
    ChainMixRenderer renderer(strip);
    NativeMixBalanceSearcher searcher;
    CommandProgress progress(cancel);
    MixSearchResult result;
    if (!searcher.search(req, renderer, extractor, progress, result, error)) return fail(error);
    if (result.cancelled || cancel.load()) return 130;

    // "Before" is the mix the operator hears now, faders included.
    if (!levels.empty()) {
        result.before = heard;
        result.proposal.levels = levels;
    }

    report.region_start_s = o.have_region ? o.start_s : 0.0;
    report.region_end_s = report.region_start_s + region_s;
    report.evaluations = result.evaluations;
    report.stopped_at_budget = result.stopped_at_budget;
    report.message = message_for(result, {guess_note, note});
    report.before = result.before;
    report.after = result.after;
    report.proposal = result.proposal;

    std::string json_text;
    MixBalanceReport check;
    if (!write_mix_balance_report(report, json_text, error) ||
        !parse_mix_balance_report(json_text, req.limits, check, error))
        return fail("the report failed its own contract: " + error);
    if (!write_report(o, json_text, error)) return fail(error);
    return 0;
}

}  // namespace sonora::analyze::app
