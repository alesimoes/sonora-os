// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-analyze (ADR-0011 §3.4, ADR-0046): the offline analysis process.
// A short-lived, non-real-time program that engine/control starts on a
// bounce of the mix and reads the result of. Subcommands (ADR-0066 §5):
//
//   sonora-analyze mastering <bounce.wav> [--target-lufs N] [--ceiling N]
//                  [--out report.json]
//   sonora-analyze key ...       (app/cmd_key.cpp, or a stub: exit 1)
//   sonora-analyze timbre ...    (app/cmd_timbre.cpp, or a stub: exit 1)
//   sonora-analyze tone ...      (app/cmd_tone.cpp, or a stub: exit 1; ADR-0072)
//   sonora-analyze vocal-balance ... (app/cmd_vocal.cpp, or a stub; ADR-0104)
//   sonora-analyze beat <file.wav> [--out report.json]
//                  (app/cmd_beat.cpp, or a stub: exit 1; ADR-0114)
//   sonora-analyze tonematch <ref.wav> --region S:E --di di.wav ...
//                  (app/cmd_tonematch.cpp, or a stub: exit 1; ADR-0309)
//   sonora-analyze mixbalance --tracks manifest.json [--target GENRE|auto] ...
//                  (app/cmd_mixbalance.cpp, or a stub: exit 1; ADR-0315)
//   sonora-analyze tonematch-neural <ref.wav> --region S:E --di di.wav --session DIR ...
//                  (app/cmd_tonematch_neural.cpp, or a stub: exit 1; ADR-0323)
//   sonora-analyze master <mix.wav> [--target-lufs N] [--ceiling N] ...
//                  (app/cmd_master.cpp, or a stub: exit 1; ADR-0318)
//   sonora-analyze vocalglue seat|harmony ...
//                  (app/cmd_vocalglue.cpp, or a stub: exit 1; ADR-0312/0313)
//   sonora-analyze tonematch-drum <ref.wav> --class kick|snare --region S:E --track owner.wav --session DIR ...
//                  (app/cmd_tonematch_drum.cpp; ADR-0325)
//   sonora-analyze separate <wav> --out-dir DIR [--method auto|model|hpss] [--model NAME] ...
//                  (app/cmd_separate.cpp; ADR-0328)
//   sonora-analyze models --licences [--distributable] ...
//                  (app/cmd_models.cpp; ADR-0328)
//   sonora-analyze render-batch <job.json> --out rows.jsonl [--count N] [--first N]
//                  (app/cmd_render_batch.cpp; ADR-0310)
//   sonora-analyze sync-tracks --session S [--reference auto|grid|TRACK] [--out report.json]
//                  (app/cmd_synctracks.cpp; ADR-0353)
//   sonora-analyze guitar-rebuild <ref.wav> --region S:E --bus guitar.wav [--out proposal.json]
//                  (app/cmd_guitar_rebuild.cpp; ADR-0379)
//   sonora-analyze guitar-layer analyze|render <bus.wav> ...
//                  (app/cmd_guitar_layer.cpp; ADR-0381)
//   sonora-analyze measure FILE | compare A B | role-profile --role ID --raw R --finished F --mix M
//                  (app/cmd_measure.cpp, cmd_compare.cpp, cmd_role_profile.cpp; plan finisher.role_rack A1)
//   sonora-analyze finisher-learn --manifest M.json --out learn.json [--profiles F]
//                  (app/cmd_finisher_learn.cpp; plan finisher.role_rack L1)
//   sonora-analyze drum-kit import|analyze|audition|build ...
//                  (app/cmd_drum_kit.cpp; ADR-0400)
//
// The mastering pass measures the bounce (mix_analysis.h), applies the mastering rules
// (mastering_rules.h) and writes a JSON report: the measurements, the
// console's settings, and each decision with its reason. The report is
// settings, never audio; the session plan that applies them is built by
// whoever holds the session (MasteringPlanner).
//
// SIGINT and SIGTERM cancel the analysis between blocks (exit 130). Exit
// 0: report written. 1: the analysis failed (the message is on stderr).
// 2: usage.
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

#include "commands.h"
#include "rules_locator.h"
#include "sonora/analyze/mastering_rules.h"
#include "sonora/json/json.h"
#include "sonora/audio_file_reader.h"

namespace {

std::atomic<bool> g_cancel{false};
extern "C" void on_signal(int) { g_cancel.store(true); }

class WavSource final : public sonora::analyze::AudioSource {
public:
    bool open(const std::string& path, std::string& error) { return reader_.open(path, error); }
    std::uint32_t channels() const override { return reader_.channels(); }
    double sample_rate() const override { return reader_.sample_rate(); }
    std::int64_t frames() const override { return reader_.frames(); }
    std::int64_t read(std::int64_t start, std::int64_t count, float* out) override {
        return reader_.read(start, count, out);
    }

private:
    sonora::AudioFileReader reader_;
};

using sonora::json::Value;

Value num(double v) { return Value::number_float(static_cast<float>(v)); }

Value settings_json(const std::vector<float>& values) {
    const auto& d = sonora::native::mastering_descriptor();
    Value o = Value::object();
    for (std::uint32_t i = 1; i < d.param_count; ++i) o.set(d.params[i].id, Value::number_float(values[i]));
    return o;
}

int usage() {
    std::fputs("usage: sonora-analyze mastering <bounce.wav> [--target-lufs N] [--ceiling N] [--out report.json]\n"
               "       sonora-analyze key ...\n"
               "       sonora-analyze timbre ...\n"
               "       sonora-analyze tone ...\n"
               "       sonora-analyze beat <file.wav> [--out report.json]\n"
               "       sonora-analyze tonematch <ref.wav> --region S:E --di di.wav ...\n"
               "       sonora-analyze mixbalance --tracks manifest.json [--target GENRE|auto] ...\n"
               "       sonora-analyze tonematch-neural <ref.wav> --region S:E --di di.wav --session DIR ...\n"
               "       sonora-analyze master <mix.wav> [--target-lufs N] [--ceiling N] ...\n"
               "       sonora-analyze vocalglue seat|harmony ...\n"
               "       sonora-analyze tonematch-drum <ref.wav> --class kick|snare --region S:E --track owner.wav "
               "--session DIR ...\n"
               "       sonora-analyze separate <wav> --out-dir DIR [--method auto|model|hpss] [--model NAME] ...\n"
               "       sonora-analyze models --licences [--distributable] ...\n"
               "       sonora-analyze render-batch <job.json> --out rows.jsonl [--count N] [--first N]\n"
               "       sonora-analyze predictor-gate <job.json> --out rows.jsonl [--warm-start auto|<model>]\n"
               "       sonora-analyze reference-fx <wav> [--out report.json] [--roles a,b] [--dry ROLE=FILE] ...\n"
               "       sonora-analyze sync-tracks --session S [--reference auto|grid|TRACK] [--tracks ID,...] ...\n"
               "       sonora-analyze guitar-rebuild <ref.wav> --region S:E --bus guitar.wav [--isolate none|hpss|ml] [--out proposal.json]\n"
               "       sonora-analyze guitar-layer analyze|render <bus.wav> ...\n"
               "       sonora-analyze finisher-learn --manifest M.json --out learn.json [--profiles F] ...\n"
               "       sonora-analyze drum-kit import|analyze|audition|build ...\n",
               stderr);
    return 2;
}

}  // namespace

namespace sonora::analyze::app {

int run_mastering_command(const std::vector<std::string>& args, const std::atomic<bool>& cancel) {
    if (args.empty()) return usage();
    const std::string& input = args[0];
    std::string out_path;
    MasteringConfig cfg;
    sonora::analyze::MasteringRules rules;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (i + 1 >= args.size()) return usage();
        if (a == "--target-lufs") {
            cfg.target_lufs = std::strtod(args[++i].c_str(), nullptr);
        } else if (a == "--ceiling") {
            cfg.ceiling_dbtp = std::strtod(args[++i].c_str(), nullptr);
        } else if (a == "--out") {
            out_path = args[++i];
        } else {
            return usage();
        }
    }

    std::string error;
    if (!load_rules(rules, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return 1;
    }
    cfg.table = &rules;
    WavSource src;
    if (!src.open(input, error)) {
        std::fprintf(stderr, "sonora-analyze: %s: %s\n", input.c_str(), error.c_str());
        return 1;
    }
    RunOptions run;
    run.cancel = &cancel;
    MixAnalysis a;
    if (!analyse_mix(src, run, a, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return error == "cancelled" ? 130 : 1;
    }
    MasteringSuggestion s;
    if (!suggest_mastering(a, cfg, s, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return 1;
    }

    Value report = Value::object();
    Value m = Value::object();
    m.set("integrated_lufs", num(a.integrated_lufs));
    m.set("max_short_term_lufs", num(a.max_short_term_lufs));
    m.set("loudness_range_lu", num(a.loudness_range_lu));
    m.set("true_peak_dbtp", num(a.true_peak_dbtp));
    m.set("crest_db", num(a.crest_db));
    m.set("plr_db", num(a.plr_db));
    m.set("correlation", num(a.correlation));
    m.set("side_mid_db", num(a.side_mid_db));
    Value bands = Value::array();
    for (int b = 0; b < kBands; ++b) bands.push(a.band_valid[b] ? num(a.band_db[b]) : Value::null());
    m.set("band_db", std::move(bands));
    report.set("measurements", std::move(m));
    report.set("settings", settings_json(s.values));
    Value findings = Value::array();
    for (const Finding& f : s.findings) {
        Value o = Value::object();
        o.set("rule", Value::string(f.rule));
        o.set("title", Value::string(f.title));
        o.set("reason", Value::string(f.reason));
        findings.push(std::move(o));
    }
    report.set("findings", std::move(findings));
    Value obs = Value::array();
    for (const std::string& o : s.observations) obs.push(Value::string(o));
    report.set("observations", std::move(obs));
    report.set("fader_trim_db", num(s.fader_trim_db));
    report.set("aimed_lufs", num(s.aimed_lufs));

    std::string text;
    if (!sonora::json::write(report, text, error)) {
        std::fprintf(stderr, "sonora-analyze: %s\n", error.c_str());
        return 1;
    }
    if (out_path.empty()) {
        std::cout << text;
    } else {
        std::ofstream f(out_path, std::ios::binary);
        f << text;
        if (!f) {
            std::fprintf(stderr, "sonora-analyze: cannot write %s\n", out_path.c_str());
            return 1;
        }
    }
    return 0;
}

}  // namespace sonora::analyze::app

namespace {

struct Command {
    const char* name;
    sonora::analyze::app::CommandFn run;
};

// The one list of subcommands; a pass brings its own app/cmd_<pass>.cpp.
const Command kCommands[] = {
    {"mastering", sonora::analyze::app::run_mastering_command},
    {"key", sonora::analyze::app::run_key_command},
    {"timbre", sonora::analyze::app::run_timbre_command},
    {"tone", sonora::analyze::app::run_tone_command},
    {"vocal-balance", sonora::analyze::app::run_vocal_balance_command},
    {"beat", sonora::analyze::app::run_beat_command},
    {"tonematch", sonora::analyze::app::run_tonematch_command},
    {"mixbalance", sonora::analyze::app::run_mixbalance_command},
    {"tonematch-neural", sonora::analyze::app::run_tonematch_neural_command},
    {"master", sonora::analyze::app::run_master_command},
    {"master2", sonora::analyze::app::run_master2_command},
    {"vocalglue", sonora::analyze::app::run_vocalglue_command},
    {"tonematch-drum", sonora::analyze::app::run_tonematch_drum_command},
    {"separate", sonora::analyze::app::run_separate_command},
    {"models", sonora::analyze::app::run_models_command},
    {"render-batch", sonora::analyze::app::run_render_batch_command},
    {"predictor-gate", sonora::analyze::app::run_predictor_gate_command},
    {"reference-fx", sonora::analyze::app::run_reference_fx_command},
    {"sync-tracks", sonora::analyze::app::run_sync_tracks_command},
    {"guitar-rebuild", sonora::analyze::app::run_guitar_rebuild_command},
    {"guitar-layer", sonora::analyze::app::run_guitar_layer_command},
    {"measure", sonora::analyze::app::run_measure_command},
    {"compare", sonora::analyze::app::run_compare_command},
    {"role-profile", sonora::analyze::app::run_role_profile_command},
    {"finisher-learn", sonora::analyze::app::run_finisher_learn_command},
    {"drum-kit", sonora::analyze::app::run_drum_kit_command},
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string name = argv[1];
    for (const Command& c : kCommands) {
        if (name != c.name) continue;
        std::signal(SIGINT, on_signal);
        std::signal(SIGTERM, on_signal);
        return c.run(std::vector<std::string>(argv + 2, argv + argc), g_cancel);
    }
    return usage();
}
